#include <core/rendering/renderer.h>
#include <core/rendering/view/skin_upload.h>
#include <core/rendering/view/sun_light.h>
#include <core/threading/jobs.h>
#include <core/rendering/render_path/render_path.h>
#include <core/scene/scene.h>
#include <core/scene/components.h>
#include <core/assets/mesh.h>
#include <core/io/embedded_resource.h>
#include <core/debug/cpu_profiler.h>
#include <glm/glm.hpp>
#include <algorithm>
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

Error Renderer::initialize(drivers::DeviceDriverVulkan& r_dd)
{
    using enum Error;

    dd = &r_dd;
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

    Error err = resources.initialize(r_dd, frame_count);
    ERR_FAIL_COND_V(err != OK, err);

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
    resources.shutdown(*dd);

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

void Renderer::load()
{
    resources.geometry.clear();
    main_view.hiz_reset_pending = true;
    for (RenderView* v : views) v->hiz_reset_pending = true;
}

void Renderer::unload()
{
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

static constexpr float DEV_SUN_ILLUMINANCE = 9.5f;
static constexpr float LIGHT_SCALE_REFERENCE = 0.3f;
static constexpr float LIGHT_SCALE_MAX = 1.0e7f;

static void _static_add(StaticInstanceCache& r_static, const Mesh& p_mesh, uint32_t p_mesh_index, uint32_t p_entity, uint32_t p_slot_base, const mat4& p_model, const vec4& p_tint, uint32_t p_flags)
{
    vec3 lo, hi;
    world_box(p_mesh, p_model, lo, hi);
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

void Renderer::_static_instances(RenderView& r_view, const Scene& p_world)
{
    StaticInstanceCache& static_insts = r_view.static_instances;
    if (static_insts.world_version == p_world.static_version && static_insts.geometry_version == resources.geometry.version && static_insts.model_version == resources.mesh_slots.version) return;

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

void Renderer::_dynamic_instances(RenderView& r_view, const Scene& p_world)
{
    const CpuScope scope("Dynamic Instances");
    FrameData& frame = r_view.frame;
    std::vector<EntityCache::Entry>& entries = r_view.entities.entries;
    if (r_view.skins.joints_full) {
        for (EntityCache::Entry& entry : entries) entry.skin = {};
        r_view.skins.clear();
    }
    frame.joint_target = (JointMatrices*)r_view.joint_buffers[current_frame].mapped;
    frame.joint_frame = current_frame;

    const uint32_t base = r_view.static_instances.count();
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
        if (pose && frame.joint_target && resources.geometry.joint_boxes(cache.mesh_index)) instance.skin_id = skin_reserve(frame, r_view.skins, cache, p_entity.index, base + (uint32_t)frame.instances_scratch.size(), continuous, *pose, cache.mesh_index, resources.geometry);
        frame.instances_scratch.push_back(instance);
        frame.transforms_scratch.push_back(Transform{ prev_mtx, model });
        frame.meshlet_ref_capacity = _ref_capacity_add(frame.meshlet_ref_capacity, mesh->meshlet_count);
    });

    for (EntityCache::Entry& entry : entries) {
        if (entry.skin.joint_base != UINT32_MAX && entry.frame != frame_number) r_view.skins.release(entry.skin);
    }
    frame.instance_count = base + (uint32_t)frame.instances_scratch.size();
}

void Renderer::_skins_write(RenderView& r_view)
{
    const CpuScope scope("Skins");
    FrameData& frame = r_view.frame;
    job_system().parallel_for((uint32_t)frame.skin_jobs.size(), 8, [&](uint32_t p_index) { skin_write(frame, r_view.entities, frame.skin_jobs[p_index], resources.geometry); }, JobPriority::HIGH, "Skins");
}

void Renderer::_camera_setup(RenderView& r_view)
{
    const CpuScope scope("Camera Setup");
    FrameData& frame = r_view.frame;
    const Camera& camera = r_view.camera;
    const uint32_t width = r_view.width;
    const uint32_t height = r_view.height;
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

void Renderer::_frustum_cull(RenderView& r_view)
{
    const CpuScope scope("Frustum Cull");
    FrameData& frame = r_view.frame;
    const StaticInstanceCache& static_insts = r_view.static_instances;
    static_insts.bvh.cull(frame.camera.frustum_planes, frame.candidates);
    for (uint32_t i : frame.candidates) frame.meshlet_ref_capacity = _ref_capacity_add(frame.meshlet_ref_capacity, static_insts.meshlet_counts[i]);
    for (uint32_t i = static_insts.count(); i < frame.instance_count; i++) frame.candidates.push_back(i);
    frame.candidate_count = (uint32_t)frame.candidates.size();
}

void Renderer::_environment_setup(RenderView& r_view, const Scene& p_world)
{
    const CpuScope scope("Environment");
    FrameData& frame = r_view.frame;
    const EnvironmentSettings& env = p_world.environment;
    frame.environment = env;
    DirectLight& light = frame.direct_light;
    const bool moon = env.moon_casts();
    const float scale = r_view.dev || r_view.light_reference <= 0.0f ? 1.0f : std::clamp(LIGHT_SCALE_REFERENCE / r_view.light_reference, 1.0f, LIGHT_SCALE_MAX);
    light.light_scale = scale;
    light.direction = env.light_direction();
    light.angular_radius = moon ? EnvironmentSettings::MOON_ANGULAR_RADIUS : EnvironmentSettings::SUN_ANGULAR_RADIUS;
    const vec3 toa = vec3(std::max(env.sun_intensity, 0.0f) * scale) * (moon ? env.moon_illumination() : 1.0f);
    light.illuminance = r_view.dev ? vec3(DEV_SUN_ILLUMINANCE) : toa * sun_transmittance(r_view.camera.position.y, -light.direction, std::max(env.haze, 0.0f));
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

void Renderer::_shadow_setup(RenderView& r_view)
{
    const CpuScope scope("Shadow Cascades");
    FrameData& frame = r_view.frame;
    frame.shadow = r_view.shadow;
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
    } else {
        frame.shadow.cascade_size[SUN_NEAR_FIELD] = 0;
    }
    sun_cascades_fit(r_view);
}

void Renderer::_terrain_update(RenderView& r_view, const Scene& p_world)
{
    if (&r_view != &main_view) return;
    if (r_view.near_field_only) {
        resources.terrain.owner = nullptr;
        return;
    }
    const CpuScope scope("Terrain");
    resources.terrain.update(p_world.guid, r_view.frame.camera, frame_number, current_frame);
    resources.terrain.owner = &r_view;
}

void Renderer::_frame_build(RenderView& r_view, const Scene& p_world)
{
    FrameData& frame = r_view.frame;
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
    frame.dev = r_view.dev;
    frame.profiling = profiling;

    _static_instances(r_view, p_world);
    _dynamic_instances(r_view, p_world);
    _skins_write(r_view);
    if (r_view.near_field_only) sun_near_field_bounds(frame, r_view.static_instances, resources.geometry);
    _camera_setup(r_view);
    _frustum_cull(r_view);
    _environment_setup(r_view, p_world);
    _shadow_setup(r_view);
    _terrain_update(r_view, p_world);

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

    main_view.graph.gpu_profiler.enabled = profiling;
    main_view.graph.gpu_profiler.frame_number = frame_number;
    for (RenderView* v : views) {
        v->graph.gpu_profiler.enabled = profiling;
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
    return ctx;
}

}
