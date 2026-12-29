#include <core/rendering/renderer.h>
#include <core/base/jobs.h>
#include <core/rendering/render_path/render_path.h>
#include <core/scene/scene.h>
#include <core/scene/components.h>
#include <core/assets/asset_common.h>
#include <core/assets/material.h>
#include <core/assets/mesh.h>
#include <core/io/embedded_resource.h>
#include <core/base/cpu_profiler.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace hh {

using namespace glm;

/***************/
/**** SETUP ****/
/***************/

Error Renderer::_view_create_buffers(RenderView& r_view)
{
    using enum Error;

    r_view.instance_buffers.resize(frame_count);
    r_view.candidate_buffers.resize(frame_count);
    r_view.transform_buffers.resize(frame_count);
    r_view.camera_buffers.resize(frame_count);
    r_view.direct_light_buffers.resize(frame_count);
    r_view.wind_buffers.resize(frame_count);
    r_view.skin_buffers.resize(frame_count);
    r_view.joint_buffers.resize(frame_count);
    r_view.skin_cache_headers.resize(frame_count);

    for (uint32_t i = 0; i < frame_count; i++) {
        r_view.instance_buffers[i] = dd->buffer_create({.size = (VkDeviceSize)MAX_INSTANCES * sizeof(Instance),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "instances"});
        r_view.candidate_buffers[i] = dd->buffer_create({.size = (VkDeviceSize)MAX_INSTANCES * sizeof(uint32_t),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "instance_candidates"});
        r_view.transform_buffers[i] = dd->buffer_create({.size = (VkDeviceSize)MAX_INSTANCES * sizeof(Transform),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "transforms"});
        r_view.camera_buffers[i] = dd->buffer_create({.size = sizeof(CameraUniform),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "camera"});
        r_view.direct_light_buffers[i] = dd->buffer_create({.size = sizeof(DirectLight),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "direct_light"});
        r_view.wind_buffers[i] = dd->buffer_create({.size = sizeof(WindUniform),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "wind"});
        r_view.skin_buffers[i] = dd->buffer_create({.size = (VkDeviceSize)MAX_SKINNED_INSTANCES * sizeof(SkinInstance),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "skins"});
        r_view.joint_buffers[i] = dd->buffer_create({.size = (VkDeviceSize)MAX_SKIN_JOINTS * sizeof(JointMatrices),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "joints"});
        r_view.skin_cache_headers[i] = dd->buffer_create({.size = sizeof(SkinCacheHeader),.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,.device_local = false,.host_visible = true,.pool = dd->bar_pool(),.name = "skin_cache_header"});
    }

    return OK;
}

void Renderer::_view_destroy_buffers(RenderView& r_view)
{
    for (size_t i = 0; i < r_view.instance_buffers.size(); i++) {
        dd->buffer_free(r_view.instance_buffers[i]);
        dd->buffer_free(r_view.candidate_buffers[i]);
        dd->buffer_free(r_view.transform_buffers[i]);
        dd->buffer_free(r_view.camera_buffers[i]);
        dd->buffer_free(r_view.direct_light_buffers[i]);
        dd->buffer_free(r_view.wind_buffers[i]);
        dd->buffer_free(r_view.skin_buffers[i]);
        dd->buffer_free(r_view.joint_buffers[i]);
        dd->buffer_free(r_view.skin_cache_headers[i]);
    }
    dd->buffer_free(r_view.skin_verts);
    r_view.frame.skin_verts = nullptr;
    r_view.skin_cache_headers.clear();
    r_view.instance_buffers.clear();
    r_view.candidate_buffers.clear();
    r_view.transform_buffers.clear();
    r_view.camera_buffers.clear();
    r_view.direct_light_buffers.clear();
    r_view.wind_buffers.clear();
    r_view.skin_buffers.clear();
    r_view.joint_buffers.clear();
}

Error Renderer::initialize(drivers::DeviceDriverVulkan& r_dd, const ProfilingSettings& p_profiling)
{
    using enum Error;

    dd = &r_dd;
    profiling = &p_profiling;
    main_view.graph.gpu_profiler.settings = &p_profiling;
    frame_count = dd->frame_count;
    current_frame = 0;

    in_flight_fences.resize(frame_count);
    image_available_semaphores.resize(frame_count);
    command_pools.resize(frame_count);
    command_buffers.resize(frame_count);
    submit_tickets.assign(frame_count, 0);
    submit_ticks.assign(frame_count, 0);

    uint32_t graphics_family = dd->cd->graphics_queue_family;

    for (uint32_t i = 0; i < frame_count; i++) {
        in_flight_fences[i] = dd->fence_create(true);
        image_available_semaphores[i] = dd->semaphore_create();
        command_pools[i] = dd->command_pool_create(graphics_family);
        command_buffers[i] = dd->command_buffer_create(command_pools[i]);
    }
    images_in_flight.assign(dd->swapchain.images.size(), VK_NULL_HANDLE);

    const uint32_t valid_bits = dd->timestamp_valid_bits(graphics_family);
    gpu_time_period_ns = dd->physical_device_properties.limits.timestampPeriod;
    gpu_time_pending.assign(frame_count, 0);
    if (valid_bits != 0 && gpu_time_period_ns > 0.0) {
        gpu_time_mask = valid_bits >= 64 ? ~0ull : ((1ull << valid_bits) - 1);
        gpu_time_pools.resize(frame_count);
        for (uint32_t i = 0; i < frame_count; i++) gpu_time_pools[i] = dd->query_pool_create_timestamp(2);
    }

    Error err = resources.textures.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = resources.geometry.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = resources.mesh_slots.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = resources.materials.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    resources.particle_programs.initialize(r_dd, frame_count);
    err = resources.terrain.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);

    err = resources.wind_noise.initialize(r_dd);
    ERR_FAIL_COND_V(err != OK, err);

    resources.material_sampler = r_dd.sampler_create({ .anisotropy = 8.0f, .name = "material" });
    resources.linear_sampler = r_dd.sampler_create({ .name = "linear" });
    resources.nearest_sampler = r_dd.sampler_create({ .filter = VK_FILTER_NEAREST, .mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST, .address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .name = "nearest" });
    ERR_FAIL_COND_V(!resources.material_sampler.sampler || !resources.linear_sampler.sampler || !resources.nearest_sampler.sampler, FAILED);

    err = main_view.graph.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    main_view.graph.declare_image_format("Backbuffer", dd->swapchain.format);

    err = _view_create_buffers(main_view);
    ERR_FAIL_COND_V(err != OK, err);

    set_size(1, 1);
    pending_width = main_view.output_width;
    pending_height = main_view.output_height;

    return OK;
}

void Renderer::shutdown()
{
    unload();
    resources.materials.shutdown();
    resources.mesh_slots.shutdown();
    resources.particle_programs.shutdown();
    resources.terrain.shutdown();
    resources.geometry.shutdown();
    resources.textures.shutdown();
    resources.studio.shutdown(*dd);
    resources.wind_noise.shutdown(*dd);
    dd->sampler_free(resources.material_sampler);
    dd->sampler_free(resources.linear_sampler);
    dd->sampler_free(resources.nearest_sampler);

    while (!views.empty()) view_destroy(*views.back());

    main_view.graph.shutdown();
    _view_collect_hiz(main_view, true);

    _view_destroy_buffers(main_view);
    _view_destroy_hiz(main_view);

    for (uint32_t i = 0; i < frame_count; i++) {
        dd->fence_free(in_flight_fences[i]);
        dd->semaphore_free(image_available_semaphores[i]);
        dd->command_pool_free(command_pools[i]);
    }
    for (drivers::DeviceDriverVulkan::QueryPool& pool : gpu_time_pools) dd->query_pool_free(pool);
    gpu_time_pools.clear();
}

/*****************/
/**** PROJECT ****/
/*****************/

Error Renderer::load(const std::filesystem::path& p_content_dir, const std::filesystem::path& p_assets_dir)
{
    using enum Error;

    resources.geometry.clear();
    main_view.hiz_reset_pending = true;
    for (RenderView* v : views) v->hiz_reset_pending = true;

    const bool authoring = !p_assets_dir.empty();
    std::error_code ec;
    if (authoring && std::filesystem::exists(p_assets_dir, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(p_assets_dir, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::filesystem::path ext = it->path().extension();
            if (ext == ".mesh") resources.mesh_slots.load(it->path());
            else if (ext == ".material") resources.materials.load(it->path());
        }
    }

    ec.clear();
    if (!std::filesystem::exists(p_content_dir, ec)) return OK;

    for (auto it = std::filesystem::recursive_directory_iterator(p_content_dir, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::filesystem::path& path = it->path();
        if (path.extension() != ".bin") continue;
        AssetHeader ah{};
        if (!read_asset_header(path, ah)) continue;
        switch (ah.type) {
            case AssetType::TEXTURE:
                resources.textures.load(ah.guid, path);
                break;
            case AssetType::MESH: {
                resources.geometry.load(ah.guid, path);
                resources.skeletons.load_mesh(ah.guid, path);
                if (authoring) break;
                std::vector<Guid> slots;
                mesh_read_materials(path, slots);
                resources.mesh_slots.set(ah.guid, ah.guid, slots);
                break;
            }
            case AssetType::PARTICLE:
                resources.particle_programs.load(ah.guid, path);
                break;
            case AssetType::TERRAIN:
                resources.terrain.register_path(ah.guid, path);
                break;
            case AssetType::MATERIAL: {
                if (authoring) break;
                Material material;
                if (material.load_cooked(path) == OK) resources.materials.set(material);
                break;
            }
            default:
                break;
        }
    }

    return OK;
}

void Renderer::unload()
{
    resources.textures.clear();
    resources.mesh_slots.clear();
    resources.materials.clear();
    resources.skeletons.clear();
    resources.particle_programs.clear();
    resources.terrain.clear();
    resources.geometry.free();
    _view_reset(main_view);
    for (RenderView* v : views) _view_reset(*v);
}

/****************/
/**** SIZING ****/
/****************/

void Renderer::_view_create_hiz(RenderView& r_view)
{
    const uint32_t hw = (((r_view.width + 1) / 2) + 63u) & ~63u;
    const uint32_t hh = (((r_view.height + 1) / 2) + 63u) & ~63u;
    uint32_t mips = 1, m = std::max(hw, hh);
    while (m > 1) { m >>= 1; mips++; }

    drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
    ci.format = VK_FORMAT_R32_SFLOAT;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    ci.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    ci.mip_levels = mips;
    ci.sizing = drivers::DeviceDriverVulkan::ImageCreateInfo::Sizing::FIXED;
    ci.fixed_width = hw;
    ci.fixed_height = hh;
    ci.pool = dd->image_persistent_pool;
    ci.name = "hiz_pyramid";
    r_view.hiz_pyramid = dd->image_create_dedicated(ci, { hw, hh });

    r_view.hiz_reset_pending = true;
}

void Renderer::_view_destroy_hiz(RenderView& r_view)
{
    if (r_view.hiz_pyramid.image) dd->image_free(r_view.hiz_pyramid);
    r_view.hiz_pyramid = {};
}

void Renderer::_view_collect_hiz(RenderView& r_view, bool p_all)
{
    for (size_t i = 0; i < r_view.hiz_retired.size();) {
        if (p_all || frame_number >= r_view.hiz_retired[i].first + frame_count) {
            dd->image_free(r_view.hiz_retired[i].second);
            r_view.hiz_retired[i] = std::move(r_view.hiz_retired.back());
            r_view.hiz_retired.pop_back();
        } else {
            ++i;
        }
    }
}

static void _internal_size(const drivers::UpscalerSdks& p_upscalers, const RenderView& p_view, uint32_t p_width, uint32_t p_height, uint32_t& r_width, uint32_t& r_height)
{
    if (p_view.upscaler != drivers::Upscaler::OFF && p_upscalers.render_size(p_view.upscaler, p_view.upscale_quality, p_width, p_height, r_width, r_height)) return;
    const float scale = std::clamp(p_view.render_scale, RenderView::MIN_RENDER_SCALE, RenderView::MAX_RENDER_SCALE);
    r_width = std::max(1u, (uint32_t)std::lround((float)p_width * scale));
    r_height = std::max(1u, (uint32_t)std::lround((float)p_height * scale));
}

static bool _size_matches(const drivers::UpscalerSdks& p_upscalers, const RenderView& p_view, uint32_t p_width, uint32_t p_height)
{
    uint32_t w, h;
    _internal_size(p_upscalers, p_view, p_width, p_height, w, h);
    return p_width == p_view.output_width && p_height == p_view.output_height && w == p_view.width && h == p_view.height;
}

Error Renderer::_view_set_size(RenderView& r_view, uint32_t p_width, uint32_t p_height)
{
    using enum Error;

    if (p_width == 0 || p_height == 0) return OK;
    if (_size_matches(dd->cd->upscalers, r_view, p_width, p_height)) return OK;
    uint32_t w, h;
    _internal_size(dd->cd->upscalers, r_view, p_width, p_height, w, h);
    r_view.output_width = p_width;
    r_view.output_height = p_height;
    r_view.camera_cut_pending = true;
    if (w == r_view.width && h == r_view.height) return OK;
    r_view.width = w;
    r_view.height = h;

    Error err = r_view.graph.set_size(w, h);
    ERR_FAIL_COND_V(err != OK, err);

    if (r_view.hiz_pyramid.image) r_view.hiz_retired.emplace_back(frame_number, std::move(r_view.hiz_pyramid));
    r_view.hiz_pyramid = {};
    _view_create_hiz(r_view);

    return OK;
}

Error Renderer::set_size(uint32_t p_width, uint32_t p_height)
{
    if (p_width == 0 || p_height == 0) return Error::OK;
    if (_size_matches(dd->cd->upscalers, main_view, p_width, p_height)) return Error::OK;
    resize_epoch++;
    return _view_set_size(main_view, p_width, p_height);
}

void Renderer::request_size(uint32_t p_width, uint32_t p_height)
{
    pending_width = p_width;
    pending_height = p_height;
}

Error Renderer::apply_pending_size()
{
    if (pending_width == 0 || pending_height == 0) return Error::OK;
    if (_size_matches(dd->cd->upscalers, main_view, pending_width, pending_height)) return Error::OK;
    return set_size(pending_width, pending_height);
}

/***************/
/**** FRAME ****/
/***************/

static void _extract_frustum_planes(const glm::mat4& vp, glm::vec4 out[6])
{
    auto row = [&](int i) { return glm::vec4(vp[0][i], vp[1][i], vp[2][i], vp[3][i]); };
    const glm::vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
    out[0] = r3 + r0;
    out[1] = r3 - r0;
    out[2] = r3 + r1;
    out[3] = r3 - r1;
    out[4] = r2;
    out[5] = r3 - r2;
    for (int i = 0; i < 6; i++) out[i] /= glm::length(glm::vec3(out[i]));
}

static uint32_t _ref_capacity_add(uint32_t p_a, uint32_t p_b)
{
    return (uint32_t)std::min<uint64_t>((uint64_t)p_a + p_b, MAX_MESHLET_REFS);
}

static void _box_transform(const vec3& p_min, const vec3& p_extent, const mat4& p_model, vec3& r_min, vec3& r_max)
{
    const vec3 half = p_extent * 0.5f;
    const vec3 center = vec3(p_model * vec4(p_min + half, 1.0f));
    vec3 extent(0.0f);
    for (int r = 0; r < 3; r++) extent[r] = std::abs(p_model[0][r]) * half.x + std::abs(p_model[1][r]) * half.y + std::abs(p_model[2][r]) * half.z;
    r_min = center - extent;
    r_max = center + extent;
}

static void _world_box(const Mesh& p_mesh, const mat4& p_model, vec3& r_min, vec3& r_max)
{
    _box_transform(p_mesh.pos_min, p_mesh.pos_extent, p_model, r_min, r_max);
}

static constexpr float DEV_SUN_ILLUMINANCE = 9.5f;
static constexpr float LIGHT_SCALE_REFERENCE = 0.3f;
static constexpr float LIGHT_SCALE_MAX = 1.0e7f;
static constexpr float PLAYER_LOD_STEPS = 4.0f;
static constexpr float PLAYER_LOD_MIN_DISTANCE = 0.1f;

static constexpr float SUN_CASCADE_RADIUS_STEP = 0.5f;
static constexpr float SUN_CASCADE_BACK_SCALE = 2.0f;
static constexpr float SUN_CASCADE_BIAS_TEXELS = 1.5f;
static constexpr float SUN_CASCADE_NORMAL_OFFSET_TEXELS = 1.5f;
static constexpr float SUN_CASCADE_FRONT_SCALE = 4.0f;
static constexpr float SUN_CASCADE_RECEIVER_REACH = 4.25f;
static constexpr float SUN_NEAR_FIELD_STEP = 0.25f;
static constexpr float SUN_NEAR_FIELD_MARGIN = 1.0f;
static constexpr float SUN_NEAR_FIELD_RECEIVER = 8.0f;
static constexpr float SUN_NEAR_FIELD_MIN_RADIUS = 1.0f;
static constexpr float SUN_NEAR_FIELD_RECEIVER_MAX = 48.0f;
static constexpr float SUN_NEAR_FIELD_MIN_ELEVATION_SIN = 0.035f;
static constexpr float SUN_NEAR_FIELD_FIT = 1.15f;
static constexpr float SUN_NEAR_FIELD_FIT_STEPS = 4.0f;
static constexpr float SUN_NEAR_FIELD_FIT_MIN_RADIUS = 0.001f;
static constexpr float SUN_NEAR_FIELD_FIT_MIN_DISTANCE = 0.1f;
static constexpr float SUN_STATIC_RECENTER = 0.2f;
static constexpr float SUN_STATIC_BACK = 600.0f;
static constexpr float SUN_STATIC_SUN_COS[3] = { 0.99999391f, 0.99996192f, 0.99996192f };
static constexpr float SUN_DYNAMIC_REUSE_SHIFT = 0.05f;
static constexpr float SUN_DYNAMIC_REUSE_SUN_COS = 0.99999391f;
static constexpr uint64_t SUN_STATIC_REFRESH_FRAMES[3] = { 240, 480, 960 };

struct SunOrtho {
    mat4 view_proj;
    vec4 params;
    vec4 planes[5];
    vec3 center;
};

static SunOrtho _sun_ortho(const vec3& p_dir_in, const vec3& p_center, float p_radius, float p_back, float p_front, uint32_t p_size)
{
    SunOrtho o{};
    const vec3 dir = normalize(p_dir_in);
    const vec3 up = std::abs(dir.y) > 0.99f ? vec3(1.0f, 0.0f, 0.0f) : vec3(0.0f, 1.0f, 0.0f);
    const mat4 rotation = lookAt(vec3(0.0f), dir, up);
    const float texel = 2.0f * p_radius / (float)std::max(p_size, 1u);
    vec3 aligned = vec3(rotation * vec4(p_center, 1.0f));
    aligned.x = std::floor(aligned.x / texel) * texel;
    aligned.y = std::floor(aligned.y / texel) * texel;
    const vec3 snapped = vec3(transpose(rotation) * vec4(aligned, 1.0f));
    const float depth_range = p_back + p_front;
    const mat4 view = lookAt(snapped - dir * p_back, snapped, up);
    mat4 proj(1.0f);
    proj[0][0] = 1.0f / p_radius;
    proj[1][1] = 1.0f / p_radius;
    proj[2][2] = -1.0f / depth_range;
    proj[3][2] = 0.0f;
    o.view_proj = proj * view;
    o.params = vec4(texel * SUN_CASCADE_NORMAL_OFFSET_TEXELS, texel * SUN_CASCADE_BIAS_TEXELS / depth_range, 1.0f / p_radius, 1.0f / depth_range);
    const vec3 right(rotation[0][0], rotation[1][0], rotation[2][0]);
    const vec3 top(rotation[0][1], rotation[1][1], rotation[2][1]);
    o.planes[0] = vec4(right, -dot(right, snapped) + p_radius);
    o.planes[1] = vec4(-right, dot(right, snapped) + p_radius);
    o.planes[2] = vec4(top, -dot(top, snapped) + p_radius);
    o.planes[3] = vec4(-top, dot(top, snapped) + p_radius);
    o.planes[4] = vec4(-dir, dot(dir, snapped) + p_front);
    o.center = snapped;
    return o;
}

static void _sun_cascade_set(FrameData& r_frame, uint32_t p_cascade, const mat4& p_view_proj, const vec4& p_params, const vec4* p_planes, uint32_t p_plane_count, const vec4& p_sphere)
{
    DirectLight& light = r_frame.direct_light;
    light.cascade_view_proj[p_cascade] = p_view_proj;
    light.cascade_params[p_cascade] = p_params;
    for (uint32_t i = 0; i < p_plane_count; i++) light.cascade_planes[p_cascade][i] = p_planes[i];
    light.cascade_plane_count[p_cascade] = p_plane_count;
    r_frame.sun_cascade_sphere[p_cascade] = p_sphere;
}

static void _sun_cascade_ortho(FrameData& r_frame, uint32_t p_cascade, const vec3& p_center, float p_radius, float p_back, float p_front)
{
    const bool rim = r_frame.studio && p_cascade == SUN_DYNAMIC0;
    const SunOrtho o = _sun_ortho(rim ? r_frame.direct_light.rim_direction : r_frame.direct_light.direction, p_center, p_radius, p_back, p_front, r_frame.shadow.cascade_size[p_cascade]);
    _sun_cascade_set(r_frame, p_cascade, o.view_proj, o.params, o.planes, 5, vec4(o.center, p_radius));
}

static void _sun_cascade_volume(DirectLight& r_light, uint32_t p_cascade, const Camera& p_camera, float p_aspect, float p_near, float p_far)
{
    const vec3 dir = normalize(r_light.direction);
    const vec3 forward = p_camera.forward();
    const vec3 right = p_camera.right();
    const vec3 up = p_camera.up();
    const float t = std::tan(p_camera.fov_y * 0.5f);
    vec3 corners[8];
    for (uint32_t i = 0; i < 8; i++) {
        const float d = (i & 4) ? p_far : p_near;
        const float x = ((i & 1) ? 1.0f : -1.0f) * d * t * p_aspect;
        const float y = ((i & 2) ? 1.0f : -1.0f) * d * t;
        corners[i] = p_camera.position + forward * d + right * x + up * y;
    }
    vec3 centroid(0.0f);
    for (const vec3& c : corners) centroid += c * 0.125f;

    static constexpr uint32_t FACES[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
    static constexpr uint32_t EDGES[12][4] = {
        { 0, 1, 0, 2 }, { 2, 3, 0, 3 }, { 0, 2, 0, 4 }, { 1, 3, 0, 5 },
        { 4, 5, 1, 2 }, { 6, 7, 1, 3 }, { 4, 6, 1, 4 }, { 5, 7, 1, 5 },
        { 0, 4, 2, 4 }, { 1, 5, 2, 5 }, { 2, 6, 3, 4 }, { 3, 7, 3, 5 },
    };
    auto inward = [&](vec3 p_normal, const vec3& p_point) {
        vec4 plane(p_normal, -dot(p_normal, p_point));
        if (dot(vec3(plane), centroid) + plane.w < 0.0f) plane = -plane;
        return plane;
    };

    vec4 faces[6];
    bool kept[6];
    for (uint32_t f = 0; f < 6; f++) {
        const vec3& a = corners[FACES[f][0]];
        const vec3 n = cross(corners[FACES[f][1]] - a, corners[FACES[f][3]] - a);
        const float len = length(n);
        faces[f] = len > 1e-6f ? inward(n / len, a) : vec4(0.0f, 0.0f, 0.0f, 1.0f);
        kept[f] = dot(vec3(faces[f]), dir) <= 0.0f;
    }

    vec4* planes = r_light.cascade_planes[p_cascade];
    uint32_t count = r_light.cascade_plane_count[p_cascade];
    for (uint32_t f = 0; f < 6 && count < SUN_CASCADE_MAX_PLANES; f++) {
        if (kept[f]) planes[count++] = faces[f];
    }
    for (const auto& e : EDGES) {
        if (kept[e[2]] == kept[e[3]] || count >= SUN_CASCADE_MAX_PLANES) continue;
        const vec3 n = cross(corners[e[1]] - corners[e[0]], dir);
        const float len = length(n);
        if (len < 1e-6f) continue;
        planes[count++] = inward(n / len, corners[e[0]]);
    }
    r_light.cascade_plane_count[p_cascade] = count;
}

static void _sun_near_field_fit(FrameData& r_frame)
{
    const vec3 lo = r_frame.near_field_min;
    const vec3 hi = r_frame.near_field_max;
    if (!all(lessThanEqual(lo, hi))) return;
    const vec3 center = (lo + hi) * 0.5f;
    const float extent = std::max(length(hi - lo) * 0.5f, SUN_NEAR_FIELD_FIT_MIN_RADIUS);
    const float radius = std::exp2(std::ceil(std::log2(extent * SUN_NEAR_FIELD_FIT) * SUN_NEAR_FIELD_FIT_STEPS) / SUN_NEAR_FIELD_FIT_STEPS);
    if (!std::isfinite(radius) || !std::isfinite(center.x + center.y + center.z)) return;
    r_frame.shadow.caster_lod_distance[SUN_NEAR_FIELD] = std::max(length(center - vec3(r_frame.camera.position)) - extent, SUN_NEAR_FIELD_FIT_MIN_DISTANCE);
    _sun_cascade_ortho(r_frame, SUN_NEAR_FIELD, center, radius, radius, radius);
    if (!r_frame.studio) return;
    r_frame.shadow.caster_lod_distance[SUN_DYNAMIC0] = r_frame.shadow.caster_lod_distance[SUN_NEAR_FIELD];
    _sun_cascade_ortho(r_frame, SUN_DYNAMIC0, center, radius, radius, radius);
    r_frame.sun_cascade_render[SUN_DYNAMIC0] = true;
}

static void _sun_near_field(FrameData& r_frame)
{
    if (r_frame.player_instance == UINT32_MAX) return;
    const vec3 lo = r_frame.player_box_min;
    const vec3 hi = r_frame.player_box_max;
    const vec3 center = (lo + hi) * 0.5f;
    float radius = std::ceil(length(hi - lo) * 0.5f / SUN_NEAR_FIELD_STEP) * SUN_NEAR_FIELD_STEP;
    radius = std::clamp(radius, SUN_NEAR_FIELD_MIN_RADIUS, r_frame.shadow.near_field_radius_max);
    if (!std::isfinite(radius) || !std::isfinite(center.x + center.y + center.z)) return;
    const float elevation_sin = std::max(-normalize(r_frame.direct_light.direction).y, SUN_NEAR_FIELD_MIN_ELEVATION_SIN);
    const float reach = std::clamp((hi.y - lo.y) / elevation_sin, SUN_NEAR_FIELD_RECEIVER, SUN_NEAR_FIELD_RECEIVER_MAX);
    _sun_cascade_ortho(r_frame, SUN_NEAR_FIELD, center, radius, radius + SUN_NEAR_FIELD_MARGIN, radius + reach);
}

static bool _sun_static_dirty(const FrameData& p_frame, const SunShadowCache& p_cache, uint32_t p_cascade, uint32_t p_slot, const vec3& p_camera, float p_radius)
{
    const SunShadowCache::Cascade& c = p_cache.cascades[p_cascade];
    if (!c.valid || c.size != p_frame.shadow.cascade_size[p_cascade] || std::abs(c.sphere.w - p_radius) > 1e-3f) return true;
    if (length(p_camera - vec3(c.sphere)) > p_radius * SUN_STATIC_RECENTER) return true;
    if (dot(normalize(c.sun), normalize(p_frame.direct_light.direction)) < SUN_STATIC_SUN_COS[p_slot]) return true;
    return p_cache.frame >= c.frame + SUN_STATIC_REFRESH_FRAMES[p_slot];
}

static void _sun_static_cascades(FrameData& r_frame, SunShadowCache& r_cache, const Camera& p_camera, const bool* p_enabled)
{
    const ShadowTuning& t = r_frame.shadow;
    const uint32_t cascades[3] = { SUN_STATIC0, SUN_STATIC1, SUN_TERRAIN };
    const float radii[3] = { t.static_radius[0], t.static_radius[1], t.terrain_radius };
    uint32_t pick = UINT32_MAX;
    uint64_t oldest = UINT64_MAX;
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t c = cascades[i];
        if (!p_enabled[c]) {
            r_cache.cascades[c].valid = false;
            continue;
        }
        if (!_sun_static_dirty(r_frame, r_cache, c, i, p_camera.position, radii[i])) continue;
        const uint64_t age = r_cache.cascades[c].valid ? r_cache.cascades[c].frame : 0;
        if (pick == UINT32_MAX || age < oldest) {
            pick = i;
            oldest = age;
        }
    }
    if (pick != UINT32_MAX) {
        const uint32_t c = cascades[pick];
        const float radius = radii[pick];
        const SunOrtho o = _sun_ortho(r_frame.direct_light.direction, p_camera.position, radius, std::max(radius, SUN_STATIC_BACK), radius, t.cascade_size[c]);
        SunShadowCache::Cascade& cache = r_cache.cascades[c];
        cache.view_proj = o.view_proj;
        cache.params = o.params;
        for (uint32_t i = 0; i < 5; i++) cache.planes[i] = o.planes[i];
        cache.plane_count = 5;
        cache.sphere = vec4(p_camera.position, radius);
        cache.sun = r_frame.direct_light.direction;
        cache.frame = r_cache.frame;
        cache.size = t.cascade_size[c];
        cache.valid = true;
        r_frame.sun_cascade_render[c] = true;
    }
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t c = cascades[i];
        const SunShadowCache::Cascade& cache = r_cache.cascades[c];
        if (!p_enabled[c] || !cache.valid) continue;
        _sun_cascade_set(r_frame, c, cache.view_proj, cache.params, cache.planes, cache.plane_count, vec4(vec3(cache.sphere), radii[i]));
    }
}

static bool _sun_dynamic_reuse(FrameData& r_frame, const SunShadowCache& p_cache, uint32_t p_cascade, const vec3& p_center, float p_radius)
{
    const SunShadowCache::Cascade& c = p_cache.cascades[p_cascade];
    if (!c.valid || (p_cache.frame & 1u) == 0 || c.frame + 1 != p_cache.frame) return false;
    if (c.size != r_frame.shadow.cascade_size[p_cascade] || std::abs(c.sphere.w - p_radius) > 1e-3f) return false;
    if (length(p_center - vec3(c.sphere)) > p_radius * SUN_DYNAMIC_REUSE_SHIFT) return false;
    if (dot(normalize(c.sun), normalize(r_frame.direct_light.direction)) < SUN_DYNAMIC_REUSE_SUN_COS) return false;
    _sun_cascade_set(r_frame, p_cascade, c.view_proj, c.params, c.planes, c.plane_count, c.sphere);
    return true;
}

static void _sun_dynamic_store(const FrameData& p_frame, SunShadowCache& r_cache, uint32_t p_cascade)
{
    const DirectLight& light = p_frame.direct_light;
    SunShadowCache::Cascade& c = r_cache.cascades[p_cascade];
    c.view_proj = light.cascade_view_proj[p_cascade];
    c.params = light.cascade_params[p_cascade];
    c.plane_count = light.cascade_plane_count[p_cascade];
    for (uint32_t i = 0; i < c.plane_count; i++) c.planes[i] = light.cascade_planes[p_cascade][i];
    c.sphere = p_frame.sun_cascade_sphere[p_cascade];
    c.sun = light.direction;
    c.frame = r_cache.frame;
    c.size = p_frame.shadow.cascade_size[p_cascade];
    c.valid = true;
}

static void _sun_cascade_fit(RenderView& r_view)
{
    FrameData& frame = r_view.frame;
    SunShadowCache& cache = r_view.sun_shadows;
    const Camera& camera = r_view.camera;
    DirectLight& light = frame.direct_light;
    cache.frame++;
    bool enabled[SUN_CASCADE_COUNT];
    for (uint32_t c = 0; c < SUN_CASCADE_COUNT; c++) {
        const bool on = frame.shadow.cascade_size[c] != 0;
        enabled[c] = on;
        if (!on) cache.cascades[c].history = false;
        if (!on && c == SUN_DYNAMIC1) cache.cascades[c].valid = false;
        frame.sun_cascade_render[c] = false;
        light.cascade_params[c] = vec4(0.0f);
        light.cascade_plane_count[c] = 0;
        frame.sun_cascade_sphere[c] = vec4(0.0f);
    }
    if (!std::isfinite(camera.position.x + camera.position.y + camera.position.z)) return;

    if (enabled[SUN_NEAR_FIELD]) {
        if (r_view.near_field_only) _sun_near_field_fit(frame);
        else _sun_near_field(frame);
        frame.sun_cascade_render[SUN_NEAR_FIELD] = light.cascade_params[SUN_NEAR_FIELD].z != 0.0f;
    }

    if (frame.studio) return;

    const float tan_y = std::tan(camera.fov_y * 0.5f);
    const float k2 = tan_y * tan_y * (1.0f + frame.aspect * frame.aspect);
    const vec3 forward = camera.forward();
    for (uint32_t d = 0; d < SUN_DYNAMIC_COUNT; d++) {
        const uint32_t c = SUN_DYNAMIC0 + d;
        if (!enabled[c]) continue;
        const float n = camera.near_z;
        const float f = std::max(frame.shadow.dynamic_splits[d], n + 1.0f);
        const float z = std::min(0.5f * (n + f) * (1.0f + k2), f);
        float radius = std::sqrt(std::max((f - z) * (f - z) + f * f * k2, (z - n) * (z - n) + n * n * k2));
        radius = std::ceil(radius / SUN_CASCADE_RADIUS_STEP) * SUN_CASCADE_RADIUS_STEP;
        if (!std::isfinite(radius) || radius <= 0.0f) continue;
        const vec3 center = camera.position + forward * z;
        if (c == SUN_DYNAMIC1 && cache.cascades[c].history && _sun_dynamic_reuse(frame, cache, c, center, radius)) continue;
        _sun_cascade_ortho(frame, c, center, radius, radius * SUN_CASCADE_BACK_SCALE, radius * SUN_CASCADE_FRONT_SCALE);
        _sun_cascade_volume(light, c, camera, frame.aspect, n, z + radius * SUN_CASCADE_RECEIVER_REACH);
        frame.sun_cascade_render[c] = true;
        if (c == SUN_DYNAMIC1) _sun_dynamic_store(frame, cache, c);
    }

    _sun_static_cascades(frame, cache, camera, enabled);
}

static void _player_lod_fit(FrameData& r_frame)
{
    const float scale = r_frame.player_lod_density;
    r_frame.player_lod_density = 0.0f;
    if (r_frame.player_instance == UINT32_MAX) return;
    const vec3 center = (r_frame.player_box_min + r_frame.player_box_max) * 0.5f;
    const float radius = length(r_frame.player_box_max - r_frame.player_box_min) * 0.5f;
    const float distance = std::max(length(center - vec3(r_frame.camera.position)) - radius, PLAYER_LOD_MIN_DISTANCE);
    const float density = r_frame.px_per_unit / distance;
    if (!std::isfinite(density) || density <= 0.0f || !std::isfinite(scale) || scale <= 0.0f) return;
    r_frame.player_lod_density = scale * std::exp2(std::ceil(std::log2(density) * PLAYER_LOD_STEPS) / PLAYER_LOD_STEPS);
}

static void _near_field_bounds(FrameData& r_frame, const StaticInstanceCache& p_static, const GeometryPool& p_geometry)
{
    vec3 lo(FLT_MAX);
    vec3 hi(-FLT_MAX);
    for (size_t i = 0; i < p_static.bounds_min.size(); i++) {
        lo = glm::min(lo, p_static.bounds_min[i]);
        hi = glm::max(hi, p_static.bounds_max[i]);
    }
    for (size_t i = 0; i < r_frame.instances_scratch.size(); i++) {
        const Instance& instance = r_frame.instances_scratch[i];
        const mat4& model = r_frame.transforms_scratch[i].curr_mtx;
        vec3 box_lo, box_hi;
        if (instance.skin_id != SKIN_NONE) {
            const SkinInstance& skin = r_frame.skins_scratch[instance.skin_id];
            _box_transform(skin.box_min, skin.box_extent, model, box_lo, box_hi);
        } else {
            const Mesh* mesh = p_geometry.get(instance.mesh_id);
            if (!mesh) continue;
            _world_box(*mesh, model, box_lo, box_hi);
        }
        lo = glm::min(lo, box_lo);
        hi = glm::max(hi, box_hi);
    }
    r_frame.near_field_min = lo;
    r_frame.near_field_max = hi;
}

static void _static_add(StaticInstanceCache& r_static, const Mesh& p_mesh, uint32_t p_mesh_index, uint32_t p_entity, uint32_t p_slot_base, const mat4& p_model, const vec4& p_tint, uint32_t p_flags)
{
    vec3 lo, hi;
    _world_box(p_mesh, p_model, lo, hi);
    Instance instance{ p_mesh_index, (uint32_t)r_static.transforms.size(), p_entity, p_slot_base };
    instance.tint = instance_tint(p_tint);
    instance.flags = p_flags;
    r_static.instances.push_back(instance);
    r_static.transforms.push_back(Transform{ p_model, p_model });
    r_static.meshlet_counts.push_back(p_mesh.meshlet_count);
    r_static.bounds_min.push_back(lo);
    r_static.bounds_max.push_back(hi);
}

static bool _model_sane(const mat4& p_m)
{
    constexpr float LIMIT = 1e7f;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) if (!std::isfinite(p_m[c][r]) || std::abs(p_m[c][r]) > LIMIT) return false;
    return true;
}

static vec4 _matrix_row(const mat4& p_m, int p_row)
{
    return vec4(p_m[0][p_row], p_m[1][p_row], p_m[2][p_row], p_m[3][p_row]);
}

static uint32_t _skin_reserve(FrameData& r_frame, SkinCache& r_skins, EntityCache::Entry& r_entry, uint32_t p_entity_index, uint32_t p_instance_id, bool p_continuous, const PoseComponent& p_pose, uint32_t p_mesh_index, const GeometryPool& p_geometry)
{
    const uint32_t joint_count = std::min<uint32_t>((uint32_t)p_pose.skin.size(), MESH_MAX_JOINTS);
    if (joint_count == 0 || r_frame.skins_scratch.size() >= MAX_SKINNED_INSTANCES) return SKIN_NONE;
    const bool split = p_pose.view_skin.size() == p_pose.skin.size();
    const uint32_t morph_count = p_geometry.morph_count(p_mesh_index);
    const bool morphed = morph_count > 0 && p_pose.morphs.size() == morph_count;
    const uint32_t morph_first = split ? joint_count * 2 : joint_count;
    const uint32_t hair_points = (uint32_t)p_pose.hair.points.size();
    const bool haired = hair_points > 0 && hair_points == p_pose.hair.dims.x * p_pose.hair.dims.y * p_pose.hair.dims.z;
    const uint32_t hair_first = morph_first + (morphed ? (morph_count + MORPHS_PER_JOINT - 1) / MORPHS_PER_JOINT : 0u);
    const uint32_t needed = hair_first + (haired ? 1 + (hair_points + HAIR_POINTS_PER_JOINT - 1) / HAIR_POINTS_PER_JOINT : 0u);
    SkinAllocation& skin = r_entry.skin;
    if (skin.joint_base == UINT32_MAX || skin.joint_size != needed) {
        r_skins.release(skin);
        if (!r_skins.joint_alloc(skin, needed)) return SKIN_NONE;
    }
    const uint32_t vertices = p_geometry.skin_vertices(p_mesh_index);
    const uint32_t shadow_first = vertices + p_geometry.lod_meshlets(p_mesh_index) * SKIN_BOX_WORDS;
    const uint32_t shadow_box_first = shadow_first + p_geometry.shadow_vertices(p_mesh_index);
    const bool moved = vertices > 0 && r_skins.vertex_alloc(skin, shadow_box_first + p_geometry.shadow_meshlets(p_mesh_index) * SKIN_BOX_WORDS);
    const bool ranged = vertices > 0 && skin.slot != UINT32_MAX && skin.vertex_base != UINT32_MAX;
    if (ranged) {
        if (const Mesh* mesh = p_geometry.get(p_mesh_index)) r_frame.skin_work_capacity += mesh->meshlet_count;
    }
    uint32_t flags = split ? SKIN_VIEW_SPLIT : 0u;
    if (!p_continuous || moved) flags |= SKIN_DISCONTINUOUS;

    const auto weighted = [](float p_weight) { return p_weight != 0.0f; };
    const bool active = morphed && (std::any_of(p_pose.morphs.begin(), p_pose.morphs.end(), weighted) || std::any_of(r_entry.prev_morphs.begin(), r_entry.prev_morphs.end(), weighted));

    const uint32_t skin_id = (uint32_t)r_frame.skins_scratch.size();
    r_frame.skins_scratch.push_back(SkinInstance{ vec3(0.0f), skin.joint_base, vec3(0.0f), joint_count | flags, p_instance_id,
        ranged ? skin.vertex_base : 0u, ranged ? vertices : 0u, ranged ? skin.slot : SKIN_SLOT_NONE,
        active ? p_geometry.morphs(p_mesh_index) : MORPH_NONE, skin.joint_base + morph_first, glm::packUnorm4x8(vec4(p_pose.blush, p_pose.wrinkles)), ranged ? skin.vertex_base + vertices : 0u, haired ? skin.joint_base + hair_first : SKIN_HAIR_NONE,
        ranged ? skin.vertex_base + shadow_first : 0u, ranged ? skin.vertex_base + shadow_box_first : 0u });
    r_frame.skin_jobs.push_back({ p_entity_index, skin_id, &p_pose, p_mesh_index, p_continuous });
    return skin_id;
}

static void _skin_rows(JointMatrices* r_target, const std::vector<mat4>& p_curr, const std::vector<mat4>& p_prev, bool p_has_prev, uint32_t p_count)
{
    for (uint32_t j = 0; j < p_count; j++) {
        const mat4& m = p_curr[j];
        const mat4& pm = p_has_prev ? p_prev[j] : m;
        JointMatrices& jm = r_target[j];
        for (int r = 0; r < 3; r++) {
            jm.curr[r] = _matrix_row(m, r);
            jm.prev[r] = _matrix_row(pm, r);
        }
    }
}

static void _morph_rows(JointMatrices* r_target, const std::vector<float>& p_curr, const std::vector<float>& p_prev, bool p_has_prev)
{
    const bool prev = p_has_prev && p_prev.size() == p_curr.size();
    for (size_t first = 0; first < p_curr.size(); first += MORPHS_PER_JOINT) {
        JointMatrices jm{};
        for (uint32_t i = 0; i < MORPHS_PER_JOINT && first + i < p_curr.size(); i++) {
            jm.curr[i / 4][i % 4] = p_curr[first + i];
            jm.prev[i / 4][i % 4] = prev ? p_prev[first + i] : p_curr[first + i];
        }
        *r_target++ = jm;
    }
}

static void _hair_rows(JointMatrices* r_target, const HairOffsets& p_curr, const std::vector<vec4>& p_prev, bool p_has_prev)
{
    const std::vector<vec4>& prev = p_has_prev && p_prev.size() == p_curr.points.size() ? p_prev : p_curr.points;
    r_target->curr[0] = vec4(p_curr.lo, p_curr.gap_min);
    r_target->curr[1] = vec4(p_curr.hi, p_curr.gap_step);
    r_target->curr[2] = vec4(vec3(p_curr.dims), p_curr.clearance);
    for (size_t i = 0; i < p_curr.points.size(); i++) {
        JointMatrices& jm = r_target[1 + i / HAIR_POINTS_PER_JOINT];
        jm.curr[i % HAIR_POINTS_PER_JOINT] = p_curr.points[i];
        jm.prev[i % HAIR_POINTS_PER_JOINT] = prev[i];
    }
}

static void _skin_write(FrameData& r_frame, EntityCache& r_entities, const FrameData::SkinJob& p_job, const GeometryPool& p_geometry)
{
    EntityCache::Entry& cache = r_entities.entries[p_job.entity_index];
    SkinAllocation& alloc = cache.skin;
    const PoseComponent& pose = *p_job.pose;
    SkinInstance& skin = r_frame.skins_scratch[p_job.skin_id];
    const uint32_t joint_count = skin.joint_count & ~(SKIN_VIEW_SPLIT | SKIN_DISCONTINUOUS);
    const bool split = (skin.joint_count & SKIN_VIEW_SPLIT) != 0;
    const uint64_t revision = pose.skin_revision;
    const bool has_prev = p_job.continuous && cache.prev_skin.size() == joint_count;
    const bool same = has_prev && cache.skin_revision == revision;
    const uint64_t prev_revision = has_prev ? cache.skin_revision : revision;
    const uint32_t k = r_frame.joint_frame;
    const bool tracked = k < SkinAllocation::JOINT_FRAMES;
    const bool stored = !split && tracked && alloc.written_curr[k] == revision && alloc.written_prev[k] == prev_revision;

    JointMatrices* target = r_frame.joint_target + alloc.joint_base;
    if (!stored) {
        _skin_rows(target, pose.skin, cache.prev_skin, has_prev, joint_count);
        const uint32_t morph_end = skin.hair_base != SKIN_HAIR_NONE ? skin.hair_base : alloc.joint_base + alloc.joint_size;
        if (skin.hair_base != SKIN_HAIR_NONE) _hair_rows(r_frame.joint_target + skin.hair_base, pose.hair, cache.prev_hair, has_prev);
        if (morph_end > skin.morph_base) _morph_rows(r_frame.joint_target + skin.morph_base, pose.morphs, cache.prev_morphs, has_prev);
        if (tracked) {
            alloc.written_curr[k] = split ? UINT64_MAX : revision;
            alloc.written_prev[k] = split ? UINT64_MAX : prev_revision;
        }
    }
    if (split) {
        _skin_rows(target + joint_count, pose.view_skin, cache.prev_view_skin, p_job.continuous && cache.prev_view_skin.size() == joint_count, joint_count);
        cache.prev_view_skin.assign(pose.view_skin.begin(), pose.view_skin.begin() + joint_count);
    } else {
        cache.prev_view_skin.clear();
    }

    if (same) {
        skin.box_min = cache.prev_box_min;
        skin.box_extent = cache.prev_box_max - cache.prev_box_min;
        return;
    }
    vec3 lo, hi;
    p_geometry.posed_box(p_job.mesh_index, pose.skin.data(), joint_count, lo, hi);
    if (skin.hair_base != SKIN_HAIR_NONE) {
        lo -= pose.hair.reach;
        hi += pose.hair.reach;
    }
    vec3 box_lo = lo, box_hi = hi;
    if (has_prev) {
        box_lo = glm::min(box_lo, cache.prev_box_min);
        box_hi = glm::max(box_hi, cache.prev_box_max);
    }
    cache.prev_box_min = lo;
    cache.prev_box_max = hi;
    cache.prev_skin.assign(pose.skin.begin(), pose.skin.begin() + joint_count);
    cache.prev_morphs = pose.morphs;
    cache.prev_hair = pose.hair.points;
    cache.skin_revision = revision;
    skin.box_min = box_lo;
    skin.box_extent = box_hi - box_lo;
}

static constexpr float AIR_BOTTOM = 6360.0f;
static constexpr float AIR_TOP = 6460.0f;
static constexpr vec3 AIR_RAYLEIGH = vec3(5.802e-3f, 13.558e-3f, 33.1e-3f);
static constexpr float AIR_RAYLEIGH_HEIGHT = 8.0f;
static constexpr float AIR_MIE = 4.44e-3f;
static constexpr float AIR_MIE_HEIGHT = 1.2f;
static constexpr vec3 AIR_OZONE = vec3(0.650e-3f, 1.881e-3f, 0.085e-3f);
static constexpr float AIR_OZONE_CENTER = 25.0f;
static constexpr float AIR_OZONE_WIDTH = 15.0f;
static constexpr float AIR_MIN_ALTITUDE = 0.0002f;
static constexpr float AIR_MAX_ALTITUDE = 90.0f;
static constexpr uint32_t AIR_SUN_STEPS = 40;

static vec3 _air_extinction(float p_radius, float p_haze)
{
    const float h = std::max(p_radius - AIR_BOTTOM, 0.0f);
    const float ozone = std::max(0.0f, 1.0f - std::abs(h - AIR_OZONE_CENTER) / AIR_OZONE_WIDTH);
    return AIR_RAYLEIGH * std::exp(-h / AIR_RAYLEIGH_HEIGHT) + vec3(AIR_MIE * std::exp(-h / AIR_MIE_HEIGHT) * p_haze) + AIR_OZONE * ozone;
}

static vec3 _sun_transmittance(float p_world_y, vec3 p_to_sun, float p_haze)
{
    const vec3 o = vec3(0.0f, AIR_BOTTOM + std::clamp(p_world_y * 0.001f, AIR_MIN_ALTITUDE, AIR_MAX_ALTITUDE), 0.0f);
    const vec3 d = normalize(p_to_sun);
    const float b = dot(o, d);
    const float ground = b * b - (dot(o, o) - AIR_BOTTOM * AIR_BOTTOM);
    if (ground >= 0.0f && -b - std::sqrt(ground) >= 0.0f) return vec3(0.0f);
    const float top = b * b - (dot(o, o) - AIR_TOP * AIR_TOP);
    if (top < 0.0f) return vec3(1.0f);
    const float t_max = -b + std::sqrt(top);
    if (t_max <= 0.0f) return vec3(1.0f);
    const float dt = t_max / (float)AIR_SUN_STEPS;
    vec3 depth = vec3(0.0f);
    for (uint32_t i = 0; i < AIR_SUN_STEPS; i++) depth += _air_extinction(length(o + d * ((float)i + 0.5f) * dt), p_haze) * dt;
    return exp(-depth);
}

void Renderer::_frame_build(RenderView& r_view, const Scene& p_world)
{
    FrameData& frame = r_view.frame;
    const Camera& camera = r_view.camera;
    const uint32_t width = r_view.width;
    const uint32_t height = r_view.height;
    frame.reset();

    const auto now = std::chrono::steady_clock::now();
    frame.dt = r_view.last_time.time_since_epoch().count() == 0 ? 0.0f : std::chrono::duration<float>(now - r_view.last_time).count();
    r_view.last_time = now;

    if (const RenderPath* path = r_view.path) {
        frame.lit = path->lit();
        frame.temporal = path->temporal();
        frame.world_sdf = path->world_sdf();
        frame.irradiance = path->irradiance();
    }

    CpuProfiler& cpu = cpu_profiler();
    StaticInstanceCache& static_insts = r_view.static_instances;
    if (static_insts.world_version != p_world.static_version || static_insts.geometry_version != resources.geometry.version || static_insts.model_version != resources.mesh_slots.version) {
        const CpuScope scope("Static Instances");
        static_insts.clear();
        p_world.view<TransformComponent, MeshInstanceComponent>(Exclude<DisabledTag>{}, [&](Entity p_entity, const TransformComponent&, const MeshInstanceComponent& p_model) {
            if (!p_model.is_static) return;
            if (static_insts.instances.size() >= MAX_INSTANCES) return;
            uint32_t mesh_index, slot_base;
            resources.mesh_slots.lookup(p_model.mesh, mesh_index, slot_base);
            const Mesh* mesh = resources.geometry.get(mesh_index);
            if (!mesh) return;
            const mat4 model = p_world.world_matrix(p_entity);
            if (!_model_sane(model)) return;
            _static_add(static_insts, *mesh, mesh_index, p_entity.index, slot_base, model, p_model.tint, p_model.terrain_mesh ? INSTANCE_FLAG_TERRAIN_MESH : 0u);
        });
        static_insts.bvh.build(static_insts.bounds_min, static_insts.bounds_max);
        static_insts.world_version = p_world.static_version;
        static_insts.geometry_version = resources.geometry.version;
        static_insts.model_version = resources.mesh_slots.version;
        static_insts.version++;
    }

    cpu.zone_begin("Dynamic Instances");
    std::vector<EntityCache::Entry>& entries = r_view.entities.entries;
    if (r_view.skins.joints_full) {
        for (EntityCache::Entry& entry : entries) entry.skin = {};
        r_view.skins.clear();
    }
    frame.joint_target = (JointMatrices*)r_view.joint_buffers[current_frame].mapped;
    frame.joint_frame = current_frame;
    uint32_t player_skin = SKIN_NONE;
    mat4 player_model(1.0f);

    const uint32_t base = static_insts.count();
    p_world.view<TransformComponent, MeshInstanceComponent>(Exclude<DisabledTag>{}, [&](Entity p_entity, const TransformComponent&, const MeshInstanceComponent& p_model) {
        if (p_model.is_static) return;
        if (base + frame.instances_scratch.size() >= MAX_INSTANCES) return;
        if (p_entity.index >= entries.size()) entries.resize(p_entity.index + 1);
        EntityCache::Entry& cache = entries[p_entity.index];
        if (cache.generation != p_entity.generation) {
            r_view.skins.release(cache.skin);
            cache = { mat4(1.0f), frame_number, p_entity.generation, GeometryPool::INVALID_MESH };
        }
        if (cache.model != p_model.mesh || cache.model_version != resources.mesh_slots.version) {
            cache.model = p_model.mesh;
            cache.model_version = resources.mesh_slots.version;
            resources.mesh_slots.lookup(p_model.mesh, cache.mesh_index, cache.slot_base);
        }
        const Mesh* mesh = resources.geometry.get(cache.mesh_index);
        if (!mesh) return;
        const mat4 model = p_world.world_matrix(p_entity);
        if (!_model_sane(model)) return;
        const bool continuous = cache.frame + 1 == frame_number;
        const mat4 prev_mtx = continuous ? cache.prev_mtx : model;
        cache.prev_mtx = model;
        cache.frame = frame_number;
        Instance instance{ cache.mesh_index, base + (uint32_t)frame.transforms_scratch.size(), p_entity.index, cache.slot_base };
        instance.tint = instance_tint(p_model.tint);
        if (p_model.terrain_mesh) instance.flags |= INSTANCE_FLAG_TERRAIN_MESH;
        const PoseComponent* pose = p_world.try_get<PoseComponent>(p_entity);
        if (pose && frame.joint_target && resources.geometry.joint_boxes(cache.mesh_index)) instance.skin_id = _skin_reserve(frame, r_view.skins, cache, p_entity.index, base + (uint32_t)frame.instances_scratch.size(), continuous, *pose, cache.mesh_index, resources.geometry);
        if (character_is_player(p_world, p_entity)) {
            instance.flags |= INSTANCE_FLAG_PLAYER;
            if (frame.player_instance == UINT32_MAX) {
                frame.player_instance = base + (uint32_t)frame.instances_scratch.size();
                frame.player_lod_density = std::max(length(vec3(model[0])), std::max(length(vec3(model[1])), length(vec3(model[2]))));
                player_skin = instance.skin_id;
                player_model = model;
                if (instance.skin_id == SKIN_NONE) _world_box(*mesh, model, frame.player_box_min, frame.player_box_max);
            }
        }
        frame.instances_scratch.push_back(instance);
        frame.transforms_scratch.push_back(Transform{ prev_mtx, model });
        frame.meshlet_ref_capacity = _ref_capacity_add(frame.meshlet_ref_capacity, mesh->meshlet_count);
    });

    for (EntityCache::Entry& entry : entries) {
        if (entry.skin.joint_base != UINT32_MAX && entry.frame != frame_number) r_view.skins.release(entry.skin);
    }
    cpu.zone_end();

    cpu.zone_begin("Skins");
    job_system().parallel_for((uint32_t)frame.skin_jobs.size(), 8, [&](uint32_t p_index) { _skin_write(frame, r_view.entities, frame.skin_jobs[p_index], resources.geometry); }, JobPriority::HIGH, "Skins");
    cpu.zone_end();
    if (player_skin != SKIN_NONE) {
        const SkinInstance& skin = frame.skins_scratch[player_skin];
        _box_transform(skin.box_min, skin.box_extent, player_model, frame.player_box_min, frame.player_box_max);
    }

    if (r_view.near_field_only) _near_field_bounds(frame, static_insts, resources.geometry);

    frame.instance_count = base + (uint32_t)frame.instances_scratch.size();

    // Camera.
    {
        const CpuScope scope("Camera Setup");
        const uint32_t out_w = r_view.output_width ? r_view.output_width : width;
        const uint32_t out_h = r_view.output_height ? r_view.output_height : height;
        const float aspect = out_h ? (float)out_w / (float)out_h : 1.0f;
        frame.aspect = aspect;

        const bool upscale = r_view.upscaler != drivers::Upscaler::OFF && !r_view.dev && frame.lit && frame.temporal && width > 0 && height > 0;
        frame.upscaler = upscale ? r_view.upscaler : drivers::Upscaler::OFF;
        frame.jitter_px = vec2(0.0f);
        if (upscale) drivers::UpscalerSdks::jitter(r_view.jitter_index++, width, out_w, frame.jitter_px.x, frame.jitter_px.y);
        const vec2 jitter_ndc = upscale ? frame.jitter_px * vec2(2.0f / (float)width, 2.0f / (float)height) : vec2(0.0f);
        mat4 jitter_mtx(1.0f);
        jitter_mtx[3][0] = jitter_ndc.x;
        jitter_mtx[3][1] = jitter_ndc.y;
        const float sdk_bias = r_view.upscaler == drivers::Upscaler::TAA ? 0.0f : -1.0f;
        frame.mip_bias = upscale ? std::log2((float)width / (float)std::max(out_w, 1u)) + sdk_bias : 0.0f;
        frame.upscale_reset = r_view.camera_cut_pending;
        frame.fov_y = camera.fov_y;

        frame.camera.curr_view_proj = jitter_mtx * camera.view_proj(aspect);
        frame.camera.prev_view_proj = r_view.camera_cut_pending ? frame.camera.curr_view_proj : r_view.prev_view_proj;
        frame.camera.alpha_dither = upscale ? (r_view.jitter_index & 63u) + 1u : 0u;
        frame.camera.jitter = vec4(jitter_ndc, r_view.camera_cut_pending ? jitter_ndc : r_view.prev_jitter);
        r_view.prev_view_proj = frame.camera.curr_view_proj;
        r_view.prev_jitter = jitter_ndc;
        frame.output_width = out_w;
        frame.output_height = out_h;
        const bool hdr_output = &r_view == &main_view && dd->swapchain.color_space == VK_COLOR_SPACE_HDR10_ST2084_EXT;
        frame.hdr_peak = hdr_output ? std::max(dd->cd->surface.display_peak_nits / FrameData::HDR_PAPER_NITS, 1.0f) : 0.0f;
        frame.motion_blur = &r_view == &main_view ? r_view.motion_blur : 0.0f;
        frame.shadow = r_view.shadow;
        frame.camera.position = vec4(camera.position, 1.0f);
        _extract_frustum_planes(frame.camera.curr_view_proj, frame.camera.frustum_planes);
        frame.camera.near_z = camera.near_z;
        frame.camera.far_z = camera.far_z;
        frame.camera.tan_half_fov_y = std::tan(camera.fov_y * 0.5f);
        frame.camera.inv_view_proj = mat4(inverse(glm::dmat4(frame.camera.curr_view_proj)));
        const vec3 ray_x = camera.right() * (frame.camera.tan_half_fov_y * aspect);
        const vec3 ray_y = camera.up() * frame.camera.tan_half_fov_y;
        frame.camera.ray_base = vec4(camera.forward() - ray_x * jitter_ndc.x - ray_y * jitter_ndc.y, 0.0f);
        frame.camera.ray_dx = vec4(ray_x, 0.0f);
        frame.camera.ray_dy = vec4(ray_y, 0.0f);
        frame.screen_px_per_unit = 0.5f * (float)(out_h ? out_h : height) / std::tan(camera.fov_y * 0.5f);
        frame.px_per_unit = frame.screen_px_per_unit * r_view.lod_bias;
        frame.hiz_history_valid = !r_view.camera_cut_pending && !r_view.hiz_reset_pending;
        frame.scene_changed = r_view.hiz_reset_pending;
    }

    cpu.zone_begin("Frustum Cull");
    static_insts.bvh.cull(frame.camera.frustum_planes, frame.candidates);
    for (uint32_t i : frame.candidates) frame.meshlet_ref_capacity = _ref_capacity_add(frame.meshlet_ref_capacity, static_insts.meshlet_counts[i]);
    for (uint32_t i = base; i < frame.instance_count; i++) frame.candidates.push_back(i);
    frame.candidate_count = (uint32_t)frame.candidates.size();
    cpu.zone_end();

    // Environment.
    {
        const CpuScope scope("Environment");
        const EnvironmentSettings& env = p_world.environment;
        frame.environment = env;
        DirectLight& light = frame.direct_light;
        const bool moon = env.moon_casts();
        const float scale = r_view.dev || r_view.light_reference <= 0.0f ? 1.0f : std::clamp(LIGHT_SCALE_REFERENCE / r_view.light_reference, 1.0f, LIGHT_SCALE_MAX);
        light.light_scale = scale;
        light.direction = env.light_direction();
        light.angular_radius = moon ? EnvironmentSettings::MOON_ANGULAR_RADIUS : EnvironmentSettings::SUN_ANGULAR_RADIUS;
        const vec3 toa = vec3(std::max(env.sun_intensity, 0.0f) * scale) * (moon ? env.moon_illumination() : 1.0f);
        light.illuminance = r_view.dev ? vec3(DEV_SUN_ILLUMINANCE) : toa * _sun_transmittance(camera.position.y, -light.direction, std::max(env.haze, 0.0f));
        frame.prev_pre_exposure = r_view.prev_pre_exposure;
        frame.camera.pre_exposure = r_view.dev ? RenderView::DEFAULT_EXPOSURE : r_view.exposure / scale;
        light.studio = 0;
        light.sky_hidden = r_view.hide_sky ? 1.0f : 0.0f;
        frame.studio = r_view.studio && !r_view.dev && resources.studio.ready(*dd);
        if (frame.studio) {
            resources.studio.apply(light, r_view.glasshouse, r_view.studio_turn);
            frame.camera.pre_exposure = 1.0f;
        }
        r_view.prev_pre_exposure = frame.camera.pre_exposure > 0.0f ? frame.camera.pre_exposure : 1.0f;
        frame.plain_materials = env.plain_materials || r_view.dev;
        frame.reflections = env.reflections && !r_view.dev;

        const float gust = std::clamp(env.gust_strength, 0.0f, 1.0f);
        frame.wind.velocity = env.wind();
        frame.wind.gust_min = 1.0f - gust;
        frame.wind.gust_max = 1.0f + gust;
        frame.wind.scroll = p_world.wind_scroll.offset;
        frame.wind.inv_tile = WindScroll::inv_tile(env);
        frame.wind.noise_index = resources.wind_noise.image.bindless_sampled;
        frame.wind.sampler_index = resources.wind_noise.sampler.bindless_sampler;
    }
    frame.dev = r_view.dev;
    if (frame.dev) {
        for (uint32_t& size : frame.shadow.cascade_size) size = 0;
        frame.shadow.cascade_size[SUN_DYNAMIC0] = DEV_CASCADE_SIZE;
        frame.shadow.dynamic_splits[0] = DEV_CASCADE_SPLIT;
        frame.shadow.caster_lod_distance[SUN_DYNAMIC0] = DEV_CASTER_LOD_DISTANCE;
    }
    if (r_view.near_field_only) {
        for (uint32_t& size : frame.shadow.cascade_size) size = 0;
        frame.shadow.cascade_size[SUN_NEAR_FIELD] = frame.dev ? DEV_CASCADE_SIZE : r_view.shadow.cascade_size[SUN_NEAR_FIELD];
        if (frame.studio) frame.shadow.cascade_size[SUN_DYNAMIC0] = StudioLight::SHADOW_SIZE;
    }
    cpu.zone_begin("Shadow Cascades");
    _player_lod_fit(frame);
    _sun_cascade_fit(r_view);
    cpu.zone_end();
    if (&r_view == &main_view && r_view.near_field_only) resources.terrain.owner = nullptr;
    else if (&r_view == &main_view) {
        const CpuScope scope("Terrain");
        resources.terrain.update(p_world.guid, frame.camera, frame_number, current_frame);
        resources.terrain.owner = &r_view;
    }

    r_view.camera_cut_pending = false;
    r_view.hiz_reset_pending = false;
}

void Renderer::_frame_upload(RenderView& r_view)
{
    FrameData& frame = r_view.frame;
    StaticInstanceCache& static_insts = r_view.static_instances;
    drivers::DeviceDriverVulkan::Buffer& ib = r_view.instance_buffers[current_frame];
    drivers::DeviceDriverVulkan::Buffer& tb = r_view.transform_buffers[current_frame];
    const uint32_t base = static_insts.count();
    if (static_insts.uploaded_version.size() != frame_count) static_insts.uploaded_version.assign(frame_count, UINT64_MAX);

    if (static_insts.uploaded_version[current_frame] != static_insts.version) {
        const CpuScope scope("Static Instance Upload");
        if (base != 0) {
            dd->buffer_update(ib, static_insts.instances.data(), (VkDeviceSize)base * sizeof(Instance));
            dd->buffer_flush(ib, 0, (VkDeviceSize)base * sizeof(Instance));
            dd->buffer_update(tb, static_insts.transforms.data(), (VkDeviceSize)base * sizeof(Transform));
            dd->buffer_flush(tb, 0, (VkDeviceSize)base * sizeof(Transform));
        }
        static_insts.uploaded_version[current_frame] = static_insts.version;
    }

    const uint32_t dynamic_count = frame.instance_count - base;
    if (dynamic_count != 0) {
        const CpuScope scope("Dynamic Instance Upload");
        const VkDeviceSize i_off = (VkDeviceSize)base * sizeof(Instance);
        const VkDeviceSize t_off = (VkDeviceSize)base * sizeof(Transform);
        dd->buffer_update(ib, frame.instances_scratch.data(), (VkDeviceSize)dynamic_count * sizeof(Instance), i_off);
        dd->buffer_flush(ib, i_off, (VkDeviceSize)dynamic_count * sizeof(Instance));
        dd->buffer_update(tb, frame.transforms_scratch.data(), (VkDeviceSize)dynamic_count * sizeof(Transform), t_off);
        dd->buffer_flush(tb, t_off, (VkDeviceSize)dynamic_count * sizeof(Transform));
    }

    if (frame.candidate_count != 0) {
        const CpuScope scope("Candidate Upload");
        drivers::DeviceDriverVulkan::Buffer& cand = r_view.candidate_buffers[current_frame];
        const VkDeviceSize bytes = (VkDeviceSize)frame.candidate_count * sizeof(uint32_t);
        dd->buffer_update(cand, frame.candidates.data(), bytes);
        dd->buffer_flush(cand, 0, bytes);
    }

    drivers::DeviceDriverVulkan::Buffer& sb = r_view.skin_buffers[current_frame];
    drivers::DeviceDriverVulkan::Buffer& jb = r_view.joint_buffers[current_frame];
    if (!frame.skins_scratch.empty()) {
        const CpuScope scope("Skin Upload");
        const VkDeviceSize skin_bytes = (VkDeviceSize)frame.skins_scratch.size() * sizeof(SkinInstance);
        const VkDeviceSize joint_bytes = (VkDeviceSize)r_view.skins.joint_top * sizeof(JointMatrices);
        dd->buffer_update(sb, frame.skins_scratch.data(), skin_bytes);
        dd->buffer_flush(sb, 0, skin_bytes);
        dd->buffer_flush(jb, 0, joint_bytes);
    }
    frame.camera.skins = sb.device_address;
    frame.camera.joints = jb.device_address;

    r_view.skins.frame++;
    if (!frame.skins_scratch.empty() && !r_view.skin_verts.buffer) {
        r_view.skin_verts = dd->buffer_create({.size = SKIN_VERTS_BYTES,.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,.device_local = true,.name = "skin_verts"});
        r_view.skins.states_clear = true;
    }
    frame.skin_verts = &r_view.skin_verts;
    drivers::DeviceDriverVulkan::Buffer& hb = r_view.skin_cache_headers[current_frame];
    SkinCacheHeader header{};
    header.frame = r_view.skins.frame;
    header.parity = r_view.skins.frame & 1u;
    header.vertex_capacity = MAX_SKIN_VERTICES;
    header.positions = r_view.skin_verts.buffer ? r_view.skin_verts.device_address : 0;
    header.normals = header.positions + SKIN_POSITIONS_BYTES;
    header.states = header.normals + SKIN_NORMALS_BYTES;
    dd->buffer_update(hb, &header, sizeof(header));
    dd->buffer_flush(hb, 0, sizeof(header));
    frame.camera.skin_cache = r_view.skin_verts.buffer ? hb.device_address : 0;

    const CpuScope scope("Uniform Upload");
    drivers::DeviceDriverVulkan::Buffer& cb = r_view.camera_buffers[current_frame];
    dd->buffer_update(cb, &frame.camera, sizeof(CameraUniform));
    dd->buffer_flush(cb, 0, sizeof(CameraUniform));

    drivers::DeviceDriverVulkan::Buffer& lb = r_view.direct_light_buffers[current_frame];
    dd->buffer_update(lb, &frame.direct_light, sizeof(DirectLight));
    dd->buffer_flush(lb, 0, sizeof(DirectLight));

    drivers::DeviceDriverVulkan::Buffer& wb = r_view.wind_buffers[current_frame];
    dd->buffer_update(wb, &frame.wind, sizeof(WindUniform));
    dd->buffer_flush(wb, 0, sizeof(WindUniform));
}

void Renderer::_gpu_time_read()
{
    if (current_frame >= gpu_time_pools.size() || !gpu_time_pending[current_frame]) return;
    gpu_time_pending[current_frame] = 0;
    uint64_t ticks[2] = {};
    if (dd->query_pool_get_results(gpu_time_pools[current_frame], 0, 2, ticks) != Error::OK) return;
    const uint64_t delta = ((ticks[1] & gpu_time_mask) - (ticks[0] & gpu_time_mask)) & gpu_time_mask;
    gpu_frame_ms = (float)((double)delta * gpu_time_period_ns * 1e-6);
}

Error Renderer::offscreen_begin()
{
    using enum Error;
    drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
    ci.format = dd->swapchain.format;
    ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.name = "offscreen_backbuffer";
    offscreen_image = dd->image_create_dedicated(ci, dd->swapchain.images[0].extent);
    ERR_FAIL_COND_V(!offscreen_image.image, FAILED);
    offscreen = true;
    return OK;
}

void Renderer::offscreen_end()
{
    if (!offscreen) return;
    dd->device_wait_idle();
    main_view.graph.framebuffers_flush();
    dd->image_free(offscreen_image);
    offscreen_image = {};
    offscreen = false;
}

Error Renderer::acquire_frame()
{
    using enum Error;

    auto& sc = dd->swapchain;
    CpuProfiler& cpu = cpu_profiler();

    if (sc.generation != swapchain_generation) {
        swapchain_generation = sc.generation;
        main_view.graph.framebuffers_flush();
        images_in_flight.assign(sc.images.size(), VK_NULL_HANDLE);
    }

    cpu.zone_begin("Frame Submit", CpuProfiler::FLAG_WAIT);
    dd->submission.wait(submit_tickets[current_frame]);
    cpu.zone_end();
    cpu.zone_begin("Frame Fence", CpuProfiler::FLAG_WAIT);
    Error err = dd->submission.failed() ? FAILED : dd->fence_wait(in_flight_fences[current_frame]);
    cpu.zone_end();
    if (err != OK) main_view.graph.breadcrumb_report();
    ERR_FAIL_COND_V(err != OK, err);
    main_view.graph.gpu_profiler.frame_submitted(current_frame, submit_ticks[current_frame]);
    for (RenderView* v : views) v->graph.gpu_profiler.frame_submitted(current_frame, submit_ticks[current_frame]);
    _gpu_time_read();

    if (!offscreen) dd->swapchain_acquire_request(image_available_semaphores[current_frame]);
    return OK;
}

Error Renderer::acquire_wait()
{
    using enum Error;

    if (offscreen) {
        frame_acquired = true;
        return OK;
    }

    auto& sc = dd->swapchain;
    CpuProfiler& cpu = cpu_profiler();

    cpu.zone_begin("Wait Submission", CpuProfiler::FLAG_WAIT);
    Error err = dd->swapchain_acquire_wait();
    cpu.zone_end();
    if (err != OK) main_view.graph.breadcrumb_report();
    ERR_FAIL_COND_V(err != OK, err);

    if (sc.image_index == UINT32_MAX) return OK;

    if (images_in_flight[sc.image_index] != VK_NULL_HANDLE) {
        cpu.zone_begin("Image Fence", CpuProfiler::FLAG_WAIT);
        dd->fence_wait(images_in_flight[sc.image_index]);
        cpu.zone_end();
    }
    images_in_flight[sc.image_index] = in_flight_fences[current_frame];

    frame_acquired = true;
    return OK;
}

Error Renderer::begin_frame(const Scene& p_world, bool p_scene)
{
    using enum Error;

    auto& sc = dd->swapchain;

    ERR_FAIL_COND_V(!frame_acquired, FAILED);

    CpuProfiler& cpu = cpu_profiler();
    cpu.zone_begin("Textures");
    resources.textures.begin_frame(frame_number, current_frame);
    cpu.zone_end();
    cpu.zone_begin("Materials");
    resources.particle_programs.begin_frame(frame_number);
    resources.materials.begin_frame(frame_number);
    resources.materials.resolve(resources.textures);
    resources.materials.upload(current_frame);
    cpu.zone_end();
    cpu.zone_begin("Geometry Streaming");
    resources.geometry.begin_frame(frame_number, current_frame, resources.mesh_slots.slot_table_address(current_frame), resources.materials.address(current_frame), resources.textures.requests.device_address);
    cpu.zone_end();
    cpu.zone_begin("Mesh Slots");
    resources.mesh_slots.resolve(resources.geometry, resources.materials);
    resources.mesh_slots.upload(current_frame);
    cpu.zone_end();
    _queued_views.clear();

    if (p_scene) {
        if (main_view.scene_skipped) {
            _view_reset(main_view);
            main_view.scene_skipped = false;
        }
        _view_begin(main_view, p_world);
    } else {
        main_view.scene_skipped = true;
        main_view.graph.begin(current_frame);
    }
    main_view.graph.import_image("Backbuffer", offscreen ? &offscreen_image : &sc.images[sc.image_index], offscreen ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0, false, true);

    return OK;
}

void Renderer::_view_begin(RenderView& r_view, const Scene& p_world)
{
    CpuProfiler& cpu = cpu_profiler();
    _view_collect_hiz(r_view, false);

    if (&p_world != r_view._last_scene) {
        _view_reset(r_view);
        r_view._last_scene = &p_world;
    }

    cpu.zone_begin("Scene Gather");
    _frame_build(r_view, p_world);
    cpu.zone_end();

    cpu.zone_begin("Upload");
    _frame_upload(r_view);
    cpu.zone_end();

    RenderGraph& graph = r_view.graph;
    graph.begin(current_frame);
    graph.import_image("HiZ", &r_view.hiz_pyramid, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true, true);

    graph.import_buffer("Camera", &r_view.camera_buffers[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    graph.import_buffer("DirectLight", &r_view.direct_light_buffers[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    graph.import_buffer("Wind", &r_view.wind_buffers[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    graph.import_buffer("Geometry", &resources.geometry.address_buffer(current_frame), VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    graph.import_buffer("Instances", &r_view.instance_buffers[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    graph.import_buffer("InstanceCandidates", &r_view.candidate_buffers[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    graph.import_buffer("Transforms", &r_view.transform_buffers[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
}

void Renderer::_view_reset(RenderView& r_view)
{
    r_view._last_scene = nullptr;
    r_view.entities.entries.clear();
    r_view.skins.clear();
    r_view.static_instances.clear();
    r_view.hiz_reset_pending = true;
    r_view.camera_cut_pending = true;
}

Error Renderer::view_create(RenderView& r_view, uint32_t p_width, uint32_t p_height)
{
    using enum Error;
    r_view.graph.gpu_profiler.settings = profiling;
    Error err = r_view.graph.initialize(*dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = _view_create_buffers(r_view);
    ERR_FAIL_COND_V(err != OK, err);
    err = _view_set_size(r_view, p_width, p_height);
    ERR_FAIL_COND_V(err != OK, err);
    _view_reset(r_view);
    views.push_back(&r_view);
    return OK;
}

void Renderer::view_destroy(RenderView& r_view)
{
    auto it = std::find(views.begin(), views.end(), &r_view);
    if (it == views.end()) return;
    views.erase(it);
    _queued_views.erase(std::remove(_queued_views.begin(), _queued_views.end(), &r_view), _queued_views.end());

    dd->device_wait_idle();
    r_view.graph.shutdown();
    _view_collect_hiz(r_view, true);
    _view_destroy_buffers(r_view);
    _view_destroy_hiz(r_view);
    r_view.width = 0;
    r_view.height = 0;
    _view_reset(r_view);
}

Error Renderer::view_render(RenderView& r_view, const Scene& p_world)
{
    using enum Error;
    if (!frame_acquired || !r_view.path) return FAILED;
    if (std::find(views.begin(), views.end(), &r_view) == views.end()) return FAILED;
    if (std::find(_queued_views.begin(), _queued_views.end(), &r_view) != _queued_views.end()) return OK;

    _view_begin(r_view, p_world);
    r_view.path->build(r_view.graph);
    cpu_profiler().zone_begin("View Compile");
    const Error err = r_view.graph.compile();
    cpu_profiler().zone_end();
    ERR_FAIL_COND_V(err != OK, err);
    _queued_views.push_back(&r_view);
    return OK;
}

Error Renderer::compile()
{
    return main_view.graph.compile();
}

Error Renderer::record()
{
    using enum Error;

    Error err = dd->command_pool_reset(command_pools[current_frame]);
    ERR_FAIL_COND_V(err != OK, err);
    err = dd->command_buffer_begin(command_buffers[current_frame], VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
    ERR_FAIL_COND_V(err != OK, err);

    VkCommandBuffer cmd = command_buffers[current_frame];

    const bool gpu_time = current_frame < gpu_time_pools.size();
    if (gpu_time) {
        dd->command_reset_query_pool(cmd, gpu_time_pools[current_frame], 0, 2);
        dd->command_write_timestamp(cmd, gpu_time_pools[current_frame], VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0);
    }

    dd->command_bind_graphics_uniform_sets(cmd, { dd->bindless_heap.set });
    dd->command_bind_compute_uniform_sets(cmd, { dd->bindless_heap.set });
    cpu_profiler().zone_begin("Geometry Uploads");
    resources.textures.record_begin(cmd);
    resources.geometry.record_begin(cmd);
    cpu_profiler().zone_end();

    main_view.graph.gpu_profiler.frame_number = frame_number;
    for (RenderView* v : views) {
        v->graph.gpu_profiler.frame_number = frame_number;
        if (std::find(_queued_views.begin(), _queued_views.end(), v) == _queued_views.end()) v->graph.gpu_profiler.poll(current_frame);
    }
    for (RenderView* v : _queued_views) v->graph.execute(cmd);
    main_view.graph.execute(cmd);
    _queued_views.clear();
    resources.geometry.record_end(cmd);
    resources.textures.record_end(cmd);

    if (gpu_time) {
        dd->command_write_timestamp(cmd, gpu_time_pools[current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 1);
        gpu_time_pending[current_frame] = 1;
    }

    err = dd->command_buffer_end(command_buffers[current_frame]);
    ERR_FAIL_COND_V(err != OK, err);

    return OK;
}

Error Renderer::end_frame()
{
    using enum Error;

    auto& sc = dd->swapchain;
    Error err = dd->fence_reset(in_flight_fences[current_frame]);
    ERR_FAIL_COND_V(err != OK, err);

    drivers::SubmissionThread::Job submit;
    submit.kind = drivers::SubmissionThread::JobKind::SUBMIT;
    submit.cmd = command_buffers[current_frame];
    submit.wait_semaphore = offscreen ? VK_NULL_HANDLE : image_available_semaphores[current_frame];
    submit.signal_semaphore = offscreen ? VK_NULL_HANDLE : sc.present_semaphores[sc.image_index];
    submit.fence = in_flight_fences[current_frame];
    submit.r_submit_ticks = &submit_ticks[current_frame];
    submit_tickets[current_frame] = dd->submission.push(submit);

    if (!offscreen) {
        drivers::SubmissionThread::Job present;
        present.kind = drivers::SubmissionThread::JobKind::PRESENT;
        present.wait_semaphore = sc.present_semaphores[sc.image_index];
        present.swapchain = sc.swapchain;
        present.image_index = sc.image_index;
        dd->submission.push(present);
    }

    current_frame = (current_frame + 1) % frame_count;
    frame_number++;
    frame_acquired = false;

    return OK;
}

RenderContext Renderer::make_context(RenderView& r_view)
{
    RenderContext ctx{};
    ctx.dd = dd;
    ctx.view = &r_view;
    ctx.resources = &resources;
    ctx.profiling = profiling;
    return ctx;
}

}
