#include <editor/assets/browser/thumbnail_cache.h>
#include <core/assets/asset_store.h>
#include <editor/assets/human/eye_presets.h>
#include <editor/assets/browser/texture_viewer.h>
#include <editor/assets/builtin/builtin_meshes.h>
#include <core/scene/scene_settings.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/human/human_library.h>
#include <core/animation/clip_player.h>
#include <toml++/toml.hpp>
#include <editor/application/editor_context.h>
#include <core/base/hash.h>
#include <core/rendering/renderer.h>
#include <core/settings/settings_apply.h>
#include <core/settings/user_settings.h>
#include <core/assets/mesh.h>
#include <core/assets/particle_asset.h>
#include <editor/documents/particle/particle_document.h>
#include <core/scene/template.h>
#include <cfloat>
#include <editor/ui/ui_style.h>
#include <core/scene/components.h>
#include <core/project/project.h>
#include <core/io/image_io.h>
#include <core/io/path.h>
#include <drivers/imgui/imgui_driver.h>
#include <glm/gtc/quaternion.hpp>
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace hh {

static constexpr uint64_t STAMP_MISSING = 0x6D697373696E6721ull;

static EnvironmentSettings _environment(float p_camera_yaw)
{
    static constexpr float SUN_ELEVATION_DEG = 34.0f;
    static constexpr float SUN_LEFT_DEG = 51.4f;
    EnvironmentSettings env;
    env.time_of_day = 12.0f;
    env.latitude = 90.0f - SUN_ELEVATION_DEG;
    env.sun_heading = degrees(p_camera_yaw) - SUN_LEFT_DEG;
    env.exposure_adapt_range = 0.0f;
    return env;
}

static uint64_t _mix(uint64_t p_h, uint64_t p_v)
{
    return hash_combine(p_h, hash_splitmix(p_v));
}

static uint64_t _stamp(const std::filesystem::path& p_path)
{
    if (p_path.empty()) return STAMP_MISSING;
    std::error_code ec;
    const std::filesystem::file_time_type t = std::filesystem::last_write_time(p_path, ec);
    if (ec) return STAMP_MISSING;
    const uintmax_t size = std::filesystem::file_size(p_path, ec);
    return _mix((uint64_t)t.time_since_epoch().count(), ec ? 0 : (uint64_t)size);
}

static void _texture_refs(const MaterialAsset& p_material, std::vector<Guid>& r_out)
{
    p_material.for_each_texture([&](Guid g) {
        if (std::find(r_out.begin(), r_out.end(), g) == r_out.end()) r_out.push_back(g);
    });
}

static drivers::DeviceDriverVulkan::Image _image_create(drivers::DeviceDriverVulkan& r_dd, const uint8_t* p_pixels)
{
    static constexpr uint32_t MIPS = 4;
    std::vector<uint8_t> chain(p_pixels, p_pixels + (size_t)ThumbnailCache::OUTPUT_SIZE * ThumbnailCache::OUTPUT_SIZE * 4);
    size_t source = 0;
    for (uint32_t mip = 1, size = ThumbnailCache::OUTPUT_SIZE / 2; mip < MIPS; mip++, size /= 2) {
        const size_t base = chain.size();
        const size_t row = (size_t)size * 2;
        chain.resize(base + (size_t)size * size * 4);
        for (size_t y = 0; y < size; y++) {
            for (size_t x = 0; x < size; x++) {
                uint32_t color[3] = {};
                uint32_t plain[3] = {};
                uint32_t alpha = 0;
                for (size_t k = 0; k < 4; k++) {
                    const uint8_t* texel = &chain[source + ((y * 2 + (k >> 1)) * row + x * 2 + (k & 1)) * 4];
                    for (size_t c = 0; c < 3; c++) {
                        color[c] += (uint32_t)texel[c] * texel[3];
                        plain[c] += texel[c];
                    }
                    alpha += texel[3];
                }
                uint8_t* out = &chain[base + (y * size + x) * 4];
                for (size_t c = 0; c < 3; c++) out[c] = (uint8_t)(alpha ? color[c] / alpha : plain[c] / 4);
                out[3] = (uint8_t)((alpha + 2) / 4);
            }
        }
        source = base;
    }
    return r_dd.image_create_texture_mips(VK_FORMAT_R8G8B8A8_SRGB, ThumbnailCache::OUTPUT_SIZE, ThumbnailCache::OUTPUT_SIZE, MIPS, chain.data(), chain.size(), "thumbnail");
}

/***************/
/**** SETUP ****/
/***************/

Error ThumbnailCache::initialize(drivers::DeviceDriverVulkan& r_dd)
{
    dd = &r_dd;
    preview_sphere = Guid::generate();
    preview_mesh = Guid::generate();
    preview_human = Guid::generate();
    return Error::OK;
}

void ThumbnailCache::shutdown(EditorContext& ctx)
{
    close(ctx);
    for (std::unique_ptr<PendingWrite>& w : writes) job_system().wait(w->counter);
    writes.clear();
}

void ThumbnailCache::close(EditorContext& ctx)
{
    if (dd) dd->device_wait_idle();
    for (auto& [guid, e] : entries) {
        if (!e.image.image) continue;
        if (ctx.imgui && ctx.renderer) ctx.imgui->texture_cache.retire(e.image.image_view, ctx.renderer->frame_number, ctx.renderer->frame_count);
        dd->image_free(e.image);
    }
    entries.clear();
    for (auto& [guid, t] : texture_views) {
        if (ctx.imgui && ctx.renderer) ctx.imgui->texture_cache.retire(t.view, ctx.renderer->frame_number, ctx.renderer->frame_count);
        vkDestroyImageView(dd->device, t.view, nullptr);
    }
    texture_views.clear();
    _collect(ctx, true);
    queue.clear();
    job = {};
    materials.clear();
    parsed_meshes.clear();
    animations.clear();

    if (ctx.renderer) {
        ctx.store->model_unload(preview_sphere);
        ctx.store->model_unload(preview_mesh);
        for (const Guid m : HumanLibrary::slots(preview_human)) ctx.store->material_unload(m);
    }
    if (path) {
        path->destroy_resources();
        delete path;
        path = nullptr;
        render_view.path = nullptr;
        if (ctx.renderer) ctx.renderer->view_destroy(render_view);
        world.shutdown();
        entity = ENTITY_NULL;
        extras.clear();
    }
}

static UserSettings _max_settings()
{
    UserSettings s;
    s.preset = (int)settings_presets.size();
    s.upscale_resolution = 0;
    for (SettingValue v : { &UserSettings::model_quality, &UserSettings::shadow_quality, &UserSettings::lighting_quality, &UserSettings::reflection_quality }) {
        const Setting* setting = settings_find(v);
        s.*v = setting ? (int)setting->levels.size() - 1 : 0;
    }
    return s;
}

Error ThumbnailCache::_ensure_view(EditorContext& ctx)
{
    using enum Error;
    if (path) return OK;
    Renderer& r = *ctx.renderer;

    Error err = r.view_create(render_view, RENDER_SIZE, RENDER_SIZE);
    ERR_FAIL_COND_V(err != OK, err);
    const UserSettings settings = _max_settings();
    settings_apply_view(settings, render_view);

    path = new ThumbnailRenderPath();
    path->ctx = r.make_context(render_view);
    err = path->create_resources();
    if (err != OK) {
        delete path;
        path = nullptr;
        r.view_destroy(render_view);
        log_write("ThumbnailCache: render path creation failed.");
        return err;
    }
    render_view.path = path;
    render_view.near_field_only = true;
    render_view.thumbnail = true;

    world.initialize();
    world.load();
    world.environment = _environment(glm::radians(CAMERA_YAW_DEG));
    entity = world.create();
    world.add<TransformComponent>(entity);
    world.add<MeshInstanceComponent>(entity, { preview_sphere });
    world.add<PoseComponent>(entity);
    return OK;
}

/**************/
/**** DISK ****/
/**************/

void ThumbnailCache::_scan_disk()
{
    disk_scanned = true;
    dir = Paths::local_data(L"thumbnails");
    if (dir.empty()) return;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (it->path().extension() != ".png") continue;
        const std::string stem = it->path().stem().string();
        if (stem.size() != Guid::CHARS * 2 + 1 || stem[Guid::CHARS] != '_') continue;
        const Guid guid = Guid::from_string(std::string_view(stem).substr(0, Guid::CHARS));
        const uint64_t key = std::strtoull(stem.c_str() + Guid::CHARS + 1, nullptr, 16);
        if (!guid.valid()) continue;
        disk[guid] = key;
    }
}

std::filesystem::path ThumbnailCache::_disk_path(Guid p_guid, uint64_t p_key) const
{
    char guid[Guid::BUFFER];
    p_guid.to_chars(guid);
    char name[64];
    std::snprintf(name, sizeof(name), "%s_%016llx.png", guid, (unsigned long long)p_key);
    return dir / name;
}

bool ThumbnailCache::_load_disk(EditorContext& ctx, Guid p_guid, Entry& r_entry, uint64_t p_key)
{
    ImageData<uint8_t, 4> img = ImageIO::load_from_file<uint8_t, 4>(_disk_path(p_guid, p_key).wstring());
    const bool ok = img.valid() && img.width == (int)OUTPUT_SIZE && img.height == (int)OUTPUT_SIZE;
    if (ok) _swap_image(ctx, r_entry, _image_create(*dd, img.pixels), p_key);
    ImageIO::free_image(img);
    if (!ok) disk.erase(p_guid);
    return ok;
}

/****************/
/**** IMAGES ****/
/****************/

void ThumbnailCache::_swap_image(EditorContext& ctx, Entry& r_entry, drivers::DeviceDriverVulkan::Image p_image, uint64_t p_key)
{
    if (!p_image.image) return;
    _retire(ctx, r_entry.image);
    r_entry.image = p_image;
    r_entry.shown_key = p_key;
}

void ThumbnailCache::_retire(EditorContext& ctx, drivers::DeviceDriverVulkan::Image& r_image)
{
    if (!r_image.image) return;
    ctx.imgui->texture_cache.retire(r_image.image_view, ctx.renderer->frame_number, ctx.renderer->frame_count);
    retired.push_back({ r_image, ctx.renderer->frame_number });
    r_image = {};
}

void ThumbnailCache::_collect(EditorContext& ctx, bool p_all)
{
    const uint64_t frame = ctx.renderer ? ctx.renderer->frame_number : 0;
    const uint32_t frames = ctx.renderer ? ctx.renderer->frame_count : 0;
    for (size_t i = 0; i < retired.size();) {
        if (p_all || frame >= retired[i].frame + frames) {
            dd->image_free(retired[i].image);
            retired[i] = std::move(retired.back());
            retired.pop_back();
        } else {
            ++i;
        }
    }
    if (ctx.renderer && !p_all) {
        for (auto it = texture_views.begin(); it != texture_views.end();) {
            const Texture* tex = ctx.renderer->resources.textures.get(it->first);
            if (tex && tex->image.image == it->second.image) {
                ++it;
                continue;
            }
            _retire_view(ctx, it->second.view);
            it = texture_views.erase(it);
        }
    }
    for (size_t i = 0; i < retired_views.size();) {
        if (p_all || frame >= retired_views[i].frame + frames) {
            vkDestroyImageView(dd->device, retired_views[i].view, nullptr);
            retired_views[i] = retired_views.back();
            retired_views.pop_back();
        } else {
            ++i;
        }
    }
    for (size_t i = 0; i < writes.size();) {
        if (!writes[i]->counter.done()) {
            ++i;
            continue;
        }
        if (!writes[i]->ok) log_write("ThumbnailCache: failed to write a thumbnail to disk.");
        writes[i] = std::move(writes.back());
        writes.pop_back();
    }
}

/*************/
/**** KEY ****/
/*************/

void ThumbnailCache::_retire_view(EditorContext& ctx, VkImageView p_view)
{
    ctx.imgui->texture_cache.retire(p_view, ctx.renderer->frame_number, ctx.renderer->frame_count);
    retired_views.push_back({ p_view, ctx.renderer->frame_number });
}

VkImageView ThumbnailCache::_texture_view(EditorContext& ctx, Guid p_guid)
{
    ctx.renderer->resources.textures.require(p_guid, RENDER_SIZE);
    const Texture* tex = ctx.renderer->resources.textures.get(p_guid);
    if (!tex) return VK_NULL_HANDLE;
    const drivers::DeviceDriverVulkan::Image& image = tex->image;
    const uint32_t channels = TextureViewer::channel_count(image.format);
    if (channels > 2) return image.image_view;

    auto it = texture_views.find(p_guid);
    if (it != texture_views.end()) {
        if (it->second.image == image.image) return it->second.view;
        _retire_view(ctx, it->second.view);
        texture_views.erase(it);
    }

    VkImageViewCreateInfo ci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    ci.image = image.image;
    ci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    ci.format = image.format;
    const VkComponentSwizzle r = VK_COMPONENT_SWIZZLE_R;
    const VkComponentSwizzle one = VK_COMPONENT_SWIZZLE_ONE;
    ci.components = channels == 1 ? VkComponentMapping{ r, r, r, one } : VkComponentMapping{ r, VK_COMPONENT_SWIZZLE_G, one, one };
    ci.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, image.mip_levels, 0, 1 };
    VkImageView view = VK_NULL_HANDLE;
    if (vkCreateImageView(dd->device, &ci, nullptr, &view) != VK_SUCCESS) return image.image_view;
    texture_views[p_guid] = TextureView{ image.image, view };
    return view;
}

std::filesystem::path ThumbnailCache::_asset_file(EditorContext& ctx, Guid p_guid) const
{
    const AssetRegistry::Entry* e = ctx.assets ? ctx.assets->find(p_guid) : nullptr;
    return e ? e->path : std::filesystem::path{};
}

std::filesystem::path ThumbnailCache::_content_file(EditorContext& ctx, Guid p_guid) const
{
    return ctx.project ? ctx.project->content_path(p_guid) : std::filesystem::path{};
}

const MaterialAsset* ThumbnailCache::_parsed_material(EditorContext& ctx, Guid p_guid, uint64_t& r_stamp)
{
    const std::filesystem::path file = _asset_file(ctx, p_guid);
    r_stamp = _stamp(file);
    if (r_stamp == STAMP_MISSING) return nullptr;
    ParsedMaterial& p = materials[p_guid];
    if (p.stamp != r_stamp) {
        p.stamp = r_stamp;
        if (p.material.load(file) != Error::OK) p.material = MaterialAsset{};
    }
    return p.material.guid == p_guid ? &p.material : nullptr;
}

const ThumbnailCache::ParsedAnimation* ThumbnailCache::_parsed_animation(EditorContext& ctx, Guid p_guid, uint64_t& r_stamp)
{
    const std::filesystem::path file = _asset_file(ctx, p_guid);
    const uint64_t asset_stamp = _stamp(file);
    const uint64_t clip_stamp = _stamp(_content_file(ctx, p_guid));
    if (asset_stamp == STAMP_MISSING || clip_stamp == STAMP_MISSING) return nullptr;
    r_stamp = _mix(asset_stamp, clip_stamp);
    ParsedAnimation& p = animations[p_guid];
    if (p.stamp != r_stamp) {
        p.stamp = r_stamp;
        p.mesh = {};
        if (p.clip.load_cooked(_content_file(ctx, p_guid)) != Error::OK) p.clip = AnimationAsset{};
        p.mesh = RigPreview::find_mesh(ctx, p.clip.skeleton);
    }
    return p.clip.frame_count && p.mesh.valid() ? &p : nullptr;
}

void ThumbnailCache::_pose_animation(Guid p_guid)
{
    auto it = animations.find(p_guid);
    const Skeleton& skeleton = rig.skeleton_data();
    if (it == animations.end() || skeleton.joint_count() == 0) return;
    const AnimationAsset& clip = it->second.clip;
    std::vector<int32_t> map;
    clip_track_map(skeleton, clip, map);
    std::vector<JointTransform> local = skeleton.rest;
    clip_sample(BoundClip{ &clip, &map }, clip.duration * ANIMATION_POSE_FRACTION, local.data());
    rig.pose(local.data());
}

bool ThumbnailCache::_pose_human(Camera& r_camera, bool p_eye)
{
    const Skeleton& skeleton = rig.skeleton_data();
    const int32_t eyes[] = { skeleton.find("eye.L"), skeleton.find("eye.R") };
    if (eyes[0] == SKELETON_NO_JOINT || eyes[1] == SKELETON_NO_JOINT) return false;

    const vec3 target = p_eye ? vec3(rig._global[eyes[0]][3]) + EYE_OFFSET : vec3(rig._global[eyes[0]][3] + rig._global[eyes[1]][3]) * 0.5f + HUMAN_OFFSET;
    const float distance = p_eye ? EYE_DISTANCE : HUMAN_DISTANCE;
    const vec3 offset(0.0f, 0.0f, 1.0f);
    r_camera.fov_y = glm::radians(p_eye ? EYE_FOV_DEG : HUMAN_FOV_DEG);
    r_camera.position = target + offset * distance;
    r_camera.rotation = glm::quatLookAt(-offset, vec3(0.0f, 1.0f, 0.0f));
    r_camera.near_z = distance * 0.5f;
    r_camera.far_z = distance + HUMAN_DEPTH;

    std::vector<JointTransform> local = skeleton.rest;
    for (const int32_t eye : eyes) {
        const vec3 look = normalize(r_camera.position - vec3(rig._global[eye][3]));
        const glm::quat turn(vec3(0.0f, 0.0f, 1.0f), look);
        const int32_t parent = skeleton.parents[eye];
        const glm::mat3 m = parent == SKELETON_NO_JOINT ? glm::mat3(1.0f) : glm::mat3(rig._global[parent]);
        const glm::quat basis = glm::normalize(glm::quat_cast(glm::mat3(normalize(m[0]), normalize(m[1]), normalize(m[2]))));
        local[eye].rotation = glm::normalize(glm::conjugate(basis) * turn * basis * skeleton.rest[eye].rotation);
    }
    rig.pose(local.data());
    return true;
}

Guid ThumbnailCache::_clip_preview_mesh(EditorContext& ctx, Guid p_clip)
{
    const std::filesystem::path file = _asset_file(ctx, p_clip);
    if (file.empty()) return {};
    toml::table tbl;
    try { tbl = toml::parse_file(file.string()); }
    catch (const toml::parse_error&) { return {}; }
    return RigPreview::find_mesh(ctx, Guid::from_string(tbl[asset_type_section(AssetType::ANIMATION)]["skeleton"].value_or(std::string())));
}

const ThumbnailCache::ParsedMesh* ThumbnailCache::_parsed_mesh(EditorContext& ctx, Guid p_guid, uint64_t& r_stamp)
{
    const std::filesystem::path file = _asset_file(ctx, p_guid);
    r_stamp = _stamp(file);
    if (r_stamp == STAMP_MISSING) return nullptr;
    ParsedMesh& p = parsed_meshes[p_guid];
    if (p.stamp != r_stamp) {
        p.stamp = r_stamp;
        if (!mesh_asset_materials(file, p.guid, p.materials)) p = ParsedMesh{ r_stamp };
    }
    return p.guid == p_guid ? &p : nullptr;
}

bool ThumbnailCache::_resolve(EditorContext& ctx, Guid p_guid, AssetType p_type, Job& r_job)
{
    r_job = {};
    r_job.guid = p_guid;
    r_job.type = p_type;
    uint64_t key = _mix(_mix(_mix(0, VERSION), (uint64_t)p_type), p_guid.value);
    key = _mix(key, MESH_VERSION);

    auto add_rig = [&](Guid p_mesh) {
        MeshRig mesh_rig;
        if (!mesh_read_rig(_content_file(ctx, p_mesh), mesh_rig) || !mesh_rig.skeleton.valid()) return;
        key = _mix(_mix(key, mesh_rig.skeleton.value), _stamp(_content_file(ctx, mesh_rig.skeleton)));
    };

    auto add_material = [&](Guid p_material) {
        uint64_t stamp = STAMP_MISSING;
        const MaterialAsset* m = _parsed_material(ctx, p_material, stamp);
        key = _mix(_mix(key, p_material.value), stamp);
        if (!m) return;
        std::vector<Guid> textures;
        _texture_refs(*m, textures);
        for (Guid t : textures) {
            key = _mix(_mix(key, t.value), _stamp(_content_file(ctx, t)));
            if (std::find(r_job.textures.begin(), r_job.textures.end(), t) == r_job.textures.end()) r_job.textures.push_back(t);
        }
    };

    switch (p_type) {
        case AssetType::MESH: {
            const uint64_t stamp = _stamp(_content_file(ctx, p_guid));
            if (stamp == STAMP_MISSING) return false;
            uint64_t asset_stamp = STAMP_MISSING;
            const ParsedMesh* m = _parsed_mesh(ctx, p_guid, asset_stamp);
            if (!m) return false;
            key = _mix(_mix(key, stamp), asset_stamp);
            add_rig(p_guid);
            r_job.model = p_guid;
            r_job.mesh = p_guid;
            r_job.materials = m->materials;
            for (size_t i = 0; i < m->materials.size(); ++i) {
                key = _mix(key, i);
                if (m->materials[i].valid()) add_material(m->materials[i]);
            }
        } break;
        case AssetType::MATERIAL: {
            uint64_t stamp = STAMP_MISSING;
            if (!_parsed_material(ctx, p_guid, stamp)) return false;
            key = _mix(_mix(key, BuiltinMeshes::SPHERE_REVISION), BuiltinMeshes::SPHERE.value);
            add_material(p_guid);
            r_job.model = preview_sphere;
            r_job.mesh = BuiltinMeshes::SPHERE;
            r_job.materials = { p_guid };
        } break;
        case AssetType::TEMPLATE: {
            const uint64_t stamp = _stamp(_asset_file(ctx, p_guid));
            if (stamp == STAMP_MISSING) return false;
            Template* tmpl = template_library().get(p_guid);
            if (!tmpl) return false;
            key = _mix(key, stamp);
            tmpl->world.view<MeshInstanceComponent>([&](Entity p_entity, const MeshInstanceComponent& p_model) {
                if (r_job.pieces.size() >= MAX_TEMPLATE_PIECES) return;
                uint64_t mesh_stamp = STAMP_MISSING;
                const ParsedMesh* m = _parsed_mesh(ctx, p_model.mesh, mesh_stamp);
                if (!m) return;
                key = _mix(_mix(_mix(key, p_model.mesh.value), mesh_stamp), _stamp(_content_file(ctx, p_model.mesh)));
                r_job.pieces.push_back({ p_model.mesh, p_model.mesh, tmpl->world.world_matrix(p_entity) });
                for (const Guid material : m->materials) {
                    if (!material.valid()) continue;
                    add_material(material);
                    if (std::find(r_job.materials.begin(), r_job.materials.end(), material) == r_job.materials.end()) r_job.materials.push_back(material);
                }
            });
            if (r_job.pieces.empty()) return false;
            r_job.model = r_job.pieces.front().model;
            r_job.mesh = r_job.pieces.front().mesh;
        } break;
        case AssetType::PARTICLE: {
            const std::filesystem::path file = _asset_file(ctx, p_guid);
            const uint64_t stamp = _stamp(file);
            ParticleAsset asset;
            if (stamp == STAMP_MISSING || asset.load(file) != Error::OK) return false;
            key = _mix(key, stamp);
            if (asset.material.valid()) {
                add_material(asset.material);
                r_job.materials = { asset.material };
            }
            r_job.radius = ParticleDocument::radius(asset);
            r_job.particles.push_back(ParticleDocument::single(asset, 0, vec3(0.0f)));
        } break;
        case AssetType::HUMAN: {
            if (!ctx.humans || ctx.humans->state(p_guid) != HumanLibrary::State::READY) return false;
            const std::filesystem::path file = _asset_file(ctx, p_guid);
            const uint64_t stamp = _stamp(file);
            const uint64_t mesh_stamp = _stamp(_content_file(ctx, p_guid));
            if (stamp == STAMP_MISSING || mesh_stamp == STAMP_MISSING || r_job.human.load(file) != Error::OK) return false;
            key = _mix(_mix(_mix(key, HUMAN_VERSION), stamp), mesh_stamp);
            for (const HumanTexture& t : BuiltinMeshes::HUMAN_TEXTURES) {
                key = _mix(key, _stamp(_content_file(ctx, t.guid)));
                r_job.textures.push_back(t.guid);
            }
            r_job.human.guid = preview_human;
            r_job.model = preview_mesh;
            r_job.mesh = p_guid;
            r_job.materials = HumanLibrary::slots(preview_human);
        } break;
        case AssetType::ANIMATION: {
            uint64_t stamp = STAMP_MISSING;
            const ParsedAnimation* a = _parsed_animation(ctx, p_guid, stamp);
            if (!a) return false;
            const uint64_t mesh_stamp = _stamp(_content_file(ctx, a->mesh));
            if (mesh_stamp == STAMP_MISSING) return false;
            key = _mix(_mix(_mix(_mix(key, stamp), a->mesh.value), mesh_stamp), (uint64_t)(ANIMATION_POSE_FRACTION * 1000.0f));
            add_rig(a->mesh);
            r_job.model = preview_mesh;
            r_job.mesh = a->mesh;
        } break;
        default:
            return false;
    }
    r_job.key = key;
    return true;
}

ThumbnailCache::Readiness ThumbnailCache::_ready(EditorContext& ctx, const Job& p_job)
{
    using enum Readiness;
    Renderer& r = *ctx.renderer;

    std::vector<Guid> meshes;
    if (p_job.type != AssetType::PARTICLE) meshes.push_back(p_job.mesh);
    std::vector<Guid> model_list;
    if (p_job.type == AssetType::MESH) model_list.push_back(p_job.model);
    for (const Piece& piece : p_job.pieces) {
        if (std::find(meshes.begin(), meshes.end(), piece.mesh) == meshes.end()) meshes.push_back(piece.mesh);
        if (std::find(model_list.begin(), model_list.end(), piece.model) == model_list.end()) model_list.push_back(piece.model);
    }
    bool settling = false;
    for (const Guid mesh : meshes) {
        if (mesh == BuiltinMeshes::SPHERE) {
            if (!BuiltinMeshes::ensure_sphere()) return FAIL;
            ctx.store->mesh_load(BuiltinMeshes::SPHERE, BuiltinMeshes::sphere_bin());
        } else if (!r.resources.geometry.get(r.resources.geometry.find(mesh))) {
            const std::filesystem::path bin = _content_file(ctx, mesh);
            if (_stamp(bin) == STAMP_MISSING) return FAIL;
            ctx.store->mesh_load(mesh, bin);
        }
        const uint32_t mesh_id = r.resources.geometry.find(mesh);
        if (!r.resources.geometry.get(mesh_id)) return FAIL;
        r.resources.geometry.require(mesh_id);
        settling = settling || !r.resources.geometry.settled(mesh_id);
    }
    if (settling) return WAIT;

    for (Guid t : p_job.textures) {
        if (r.resources.textures.get(t)) {
            r.resources.textures.require(t, RENDER_SIZE);
            settling = settling || !r.resources.textures.settled(t);
            continue;
        }
        const std::filesystem::path bin = _content_file(ctx, t);
        if (_stamp(bin) == STAMP_MISSING) continue;
        ctx.store->texture_load(t, bin);
        if (!r.resources.textures.get(t)) return WAIT;
        r.resources.textures.require(t, RENDER_SIZE);
        settling = settling || !r.resources.textures.settled(t);
    }
    if (settling) return WAIT;

    for (Guid g : p_job.materials) {
        if (!g.valid()) continue;
        auto parsed = materials.find(g);
        if (parsed == materials.end() || parsed->second.material.guid != g) continue;
        const MaterialAsset* cached = ctx.store->material(g);
        if (!cached) {
            ctx.store->material_set(parsed->second.material);
            return WAIT;
        }
        if (*cached != parsed->second.material) return WAIT;
    }

    bool loading = false;
    for (const Guid model : model_list) {
        auto parsed = parsed_meshes.find(model);
        if (parsed == parsed_meshes.end() || parsed->second.guid != model) return FAIL;
        const AssetStore::Model* cached = ctx.store->model(model);
        if (!cached || cached->mesh != model || cached->materials != parsed->second.materials) {
            ctx.store->load_source(_asset_file(ctx, model));
            loading = true;
        }
    }
    return loading ? WAIT : READY;
}

/****************/
/**** UPDATE ****/
/****************/

bool ThumbnailCache::supports(AssetType p_type)
{
    switch (p_type) {
        case AssetType::TEXTURE:
        case AssetType::MESH:
        case AssetType::MATERIAL:
        case AssetType::ANIMATION:
        case AssetType::TEMPLATE:
        case AssetType::PARTICLE:
        case AssetType::HUMAN:
            return true;
        default:
            return false;
    }
}

VkImageView ThumbnailCache::get(EditorContext& ctx, Guid p_guid, AssetType p_type)
{
    if (!p_guid.valid() || !ctx.renderer || !supports(p_type)) return VK_NULL_HANDLE;
    if (p_type == AssetType::TEXTURE) return _texture_view(ctx, p_guid);
    Entry& e = entries[p_guid];
    if (e.type != p_type) {
        e.type = p_type;
        e.key = e.shown_key = e.failed_key = 0;
        e.next_check = 0.0;
    }
    e.seen_frame = ctx.renderer->frame_number;
    return e.image.image_view;
}

void ThumbnailCache::update(EditorContext& ctx)
{
    if (!ctx.renderer || !ctx.project || !ctx.imgui || !ctx.renderer->frame_acquired) return;
    Renderer& r = *ctx.renderer;
    if (!disk_scanned) _scan_disk();
    _collect(ctx, false);

    if (path) {
        uint64_t ticket = 0;
        if (path->capture.collect(r.current_frame, ticket, pixels) && job.state == JobState::RENDERING && ticket == job.ticket) _finish(ctx);
    }
    if (job.state == JobState::RENDERING && r.frame_number > job.frame + r.frame_count + RENDER_TIMEOUT_FRAMES) job = {};
    if (job.state == JobState::PREPARED && r.frame_number > job.frame) _render(ctx);

    _check_visible(ctx);
    if (job.state == JobState::NONE) _start_next(ctx);
}

void ThumbnailCache::_check_visible(EditorContext& ctx)
{
    const uint64_t frame = ctx.renderer->frame_number;
    const double now = ImGui::GetTime();
    for (auto& [guid, e] : entries) {
        if (e.seen_frame + VISIBLE_FRAMES < frame || now < e.next_check) continue;
        e.next_check = now + CHECK_INTERVAL_S;
        Job resolved;
        if (!_resolve(ctx, guid, e.type, resolved)) continue;
        e.key = resolved.key;
        if (resolved.key == e.shown_key || resolved.key == e.failed_key || e.queued) continue;
        if (auto it = disk.find(guid); it != disk.end() && it->second == resolved.key && _load_disk(ctx, guid, e, resolved.key)) continue;
        if (job.state != JobState::NONE && job.guid == guid && job.key == resolved.key) continue;
        e.queued = true;
        queue.push_back(guid);
    }
}

void ThumbnailCache::_start_next(EditorContext& ctx)
{
    Renderer& r = *ctx.renderer;
    const Guid eye_human = eye_next != NO_EYE ? _eye_human(ctx) : Guid{};
    if (eye_human.valid()) get(ctx, eye_human, AssetType::HUMAN);
    for (uint32_t attempt = 0; attempt < START_ATTEMPTS && (eye_human.valid() || !queue.empty()); ++attempt) {
        const Guid guid = eye_human.valid() ? eye_human : queue.front();
        if (!eye_human.valid()) queue.pop_front();
        auto it = entries.find(guid);
        if (it == entries.end()) continue;
        Entry& e = it->second;
        if (!eye_human.valid()) e.queued = false;
        if (e.seen_frame + VISIBLE_FRAMES < r.frame_number) continue;

        Job next;
        if (!_resolve(ctx, guid, e.type, next)) continue;
        if (eye_human.valid()) {
            next.eye = eye_next;
            next.human.eyes = EYE_PRESETS[eye_next].eyes;
        } else {
            e.key = next.key;
            if (next.key == e.shown_key) continue;
        }

        const Readiness ready = _ready(ctx, next);
        if (ready == Readiness::FAIL) {
            if (next.eye != NO_EYE) {
                eye_next = NO_EYE;
                return;
            }
            e.failed_key = next.key;
            continue;
        }
        if (ready == Readiness::WAIT) {
            if (eye_human.valid()) return;
            e.queued = true;
            queue.push_back(guid);
            continue;
        }
        if (_ensure_view(ctx) != Error::OK) return;

        const bool tmpl = next.type == AssetType::TEMPLATE;
        const bool particle = next.type == AssetType::PARTICLE;
        rig.invalidate();
        rig.refresh(ctx, tmpl || particle ? Guid{} : next.mesh);
        if (next.type == AssetType::ANIMATION) _pose_animation(next.guid);
        const bool human = next.type == AssetType::HUMAN;
        if (human && !_pose_human(next.camera, next.eye != NO_EYE)) {
            if (next.eye != NO_EYE) {
                eye_next = NO_EYE;
                return;
            }
            e.failed_key = next.key;
            continue;
        }
        rig.apply(world, entity);
        vec3 center(0.0f);
        float bounds_radius = next.radius;
        const bool has_mesh = particle ? true : tmpl ? _template_bounds(ctx, next, center, bounds_radius) : rig.bounds(r.resources.geometry, next.mesh, center, bounds_radius);
        if (!has_mesh) continue;
        const float fov = glm::radians(CAMERA_FOV_DEG);
        if (next.type == AssetType::MATERIAL) bounds_radius = BuiltinMeshes::SPHERE_RADIUS;
        const float radius = std::max(bounds_radius, 0.001f);
        const float distance = radius / std::sin(fov * 0.5f) * FRAME_MARGIN;
        const float yaw = glm::radians(CAMERA_YAW_DEG);
        const float pitch = glm::radians(CAMERA_PITCH_DEG);
        const glm::vec3 offset(std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw));
        if (human) {
            HumanLibrary::set_materials(*ctx.store, next.human);
        } else {
            next.camera.fov_y = fov;
            next.camera.position = center + offset * distance;
            next.camera.rotation = glm::quatLookAt(-offset, glm::vec3(0.0f, 1.0f, 0.0f));
            next.camera.near_z = std::max(distance - radius * 1.5f, distance * 0.01f);
            next.camera.far_z = distance + radius * 2.0f;
        }

        if (next.type != AssetType::MESH && !tmpl && !particle) ctx.store->model_set(next.model, next.mesh, next.materials);
        if (MeshInstanceComponent* mc = world.try_get<MeshInstanceComponent>(entity); mc && mc->mesh != next.model) {
            mc->mesh = next.model;
            world.touch(entity);
        }
        _place_template(next);
        next.state = JobState::PREPARED;
        next.frame = r.frame_number;
        job = std::move(next);
        return;
    }
}

bool ThumbnailCache::_template_bounds(EditorContext& ctx, const Job& p_job, vec3& r_center, float& r_radius) const
{
    const GeometryPool& geometry = ctx.renderer->resources.geometry;
    vec3 lo(FLT_MAX);
    vec3 hi(-FLT_MAX);
    bool any = false;
    for (const Piece& piece : p_job.pieces) {
        const Mesh* mesh = geometry.get(geometry.find(piece.mesh));
        if (!mesh) continue;
        const mat4& m = piece.matrix;
        const float s = std::max(length(vec3(m[0])), std::max(length(vec3(m[1])), length(vec3(m[2]))));
        const vec3 c = vec3(m * vec4(vec3(mesh->bounds_sphere), 1.0f));
        const vec3 r(mesh->bounds_sphere.w * s);
        lo = min(lo, c - r);
        hi = max(hi, c + r);
        any = true;
    }
    if (!any) return false;
    r_center = (lo + hi) * 0.5f;
    r_radius = length(hi - lo) * 0.5f;
    return true;
}

void ThumbnailCache::_place_template(const Job& p_job)
{
    for (const Entity e : extras) world.destroy(e);
    extras.clear();
    TransformComponent* xf = world.try_get<TransformComponent>(entity);
    if (!xf) return;
    *xf = p_job.pieces.empty() ? TransformComponent{} : transform_from_matrix(p_job.pieces.front().matrix);
    world.touch(entity);
    for (size_t i = 1; i < p_job.pieces.size(); ++i) {
        const Entity e = world.create();
        world.add<TransformComponent>(e, transform_from_matrix(p_job.pieces[i].matrix));
        world.add<MeshInstanceComponent>(e, { p_job.pieces[i].model });
        extras.push_back(e);
    }
}

void ThumbnailCache::_render(EditorContext& ctx)
{
    Renderer& r = *ctx.renderer;
    render_view.camera = job.camera;
    render_view.studio = job.type == AssetType::HUMAN;
    render_view.particles = job.particles;
    if (job.warm == 0) {
        render_view.camera_cut_pending = true;
        path->capture.restart = true;
        path->capture.iris_only = job.eye != NO_EYE;
    }
    render_view.hide_sky = std::none_of(job.materials.begin(), job.materials.end(), [&](Guid g) { return (r.resources.materials.bin_of(r.resources.materials.index_of(g)) & RASTER_BIN_TRANSLUCENT) != 0; });
    const bool last = job.warm >= WARMUP_FRAMES;
    job.ticket = last ? ++ticket_serial : 0;
    path->capture.request = job.ticket;
    if (r.view_render(render_view, world) != Error::OK) {
        path->capture.request = 0;
        job = {};
        return;
    }
    job.frame = r.frame_number;
    if (last) job.state = JobState::RENDERING;
    else job.warm++;
}

std::filesystem::path ThumbnailCache::eye_presets_file()
{
    return Paths::roaming_data() / L"eye_presets.png";
}

void ThumbnailCache::render_eye_presets()
{
    eye_next = 0;
    eye_sheet.assign((size_t)OUTPUT_SIZE * EyePreset::COLUMNS * OUTPUT_SIZE * EYE_PRESET_ROWS * 4, 0);
}

Guid ThumbnailCache::_eye_human(EditorContext& ctx) const
{
    if (!ctx.humans) return {};
    for (const auto& [guid, state] : ctx.humans->states) if (state == HumanLibrary::State::READY) return guid;
    return {};
}

void ThumbnailCache::_finish_eye(int32_t p_eye)
{
    if (p_eye != eye_next) return;
    const uint32_t width = OUTPUT_SIZE * EyePreset::COLUMNS;
    const uint32_t x = (uint32_t)p_eye % EyePreset::COLUMNS * OUTPUT_SIZE;
    const uint32_t y = (uint32_t)p_eye / EyePreset::COLUMNS * OUTPUT_SIZE;
    for (uint32_t row = 0; row < OUTPUT_SIZE; row++) std::memcpy(eye_sheet.data() + ((size_t)(y + row) * width + x) * 4, pixels.data() + (size_t)row * OUTPUT_SIZE * 4, (size_t)OUTPUT_SIZE * 4);
    if (++eye_next < (int32_t)EYE_PRESET_COUNT) return;
    eye_next = NO_EYE;
    ImageData<uint8_t, 4> img{};
    img.pixels = eye_sheet.data();
    img.width = (int)width;
    img.height = (int)(OUTPUT_SIZE * EYE_PRESET_ROWS);
    const std::filesystem::path file = eye_presets_file();
    const bool ok = ImageIO::save_png(file.wstring(), img);
    log_write(ok ? "Eye presets: saved %s" : "Eye presets: failed to write %s", file.string().c_str());
}

void ThumbnailCache::_finish(EditorContext& ctx)
{
    const Job done = std::move(job);
    job = {};
    if (done.eye != NO_EYE) {
        _finish_eye(done.eye);
        return;
    }
    auto it = entries.find(done.guid);
    if (it == entries.end()) return;
    Entry& e = it->second;

    _swap_image(ctx, e, _image_create(*dd, pixels.data()), done.key);
    if (dir.empty()) return;

    std::filesystem::path old;
    if (auto d = disk.find(done.guid); d != disk.end() && d->second != done.key) old = _disk_path(done.guid, d->second);
    disk[done.guid] = done.key;
    PendingWrite* write = writes.emplace_back(std::make_unique<PendingWrite>()).get();
    job_system().run_background_owned([write, file = _disk_path(done.guid, done.key), old, data = pixels]() mutable {
        ImageData<uint8_t, 4> img{};
        img.pixels = data.data();
        img.width = (int)OUTPUT_SIZE;
        img.height = (int)OUTPUT_SIZE;
        const bool ok = ImageIO::save_png(file.wstring(), img);
        std::error_code ec;
        if (ok && !old.empty()) std::filesystem::remove(old, ec);
        write->ok = ok;
    }, &write->counter, "Thumbnail Write");
}

}
