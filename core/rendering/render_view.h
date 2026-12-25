#pragma once
#include <core/base/debug_draw.h>
#include <core/base/error.h>
#include <core/rendering/features/simulation/particle_batch.h>
#include <core/rendering/gpu/camera.h>
#include <core/rendering/gpu/direct_light.h>
#include <core/rendering/gpu/instance.h>
#include <core/rendering/gpu/skin.h>
#include <core/rendering/gpu/wind.h>
#include <core/rendering/render_graph.h>
#include <core/rendering/view_cache.h>
#include <core/scene/camera.h>
#include <core/scene/scene_settings.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <chrono>
#include <cstdint>
#include <glm/glm.hpp>
#include <utility>
#include <vector>

namespace hh {

struct PoseComponent;
struct RenderPath;
struct Scene;

struct ShadowTuning
{
    uint32_t cascade_size[SUN_CASCADE_COUNT] = { 2048, 2048, 2048, 2048, 2048, 2048 };
    float dynamic_splits[SUN_DYNAMIC_COUNT] = { 16.0f, 64.0f };
    float static_radius[2] = { 160.0f, 640.0f };
    float terrain_radius = 2000.0f;
    float near_field_radius_max = 4.0f;
    float caster_lod_distance[SUN_CASCADE_COUNT] = { 2.0f, 8.0f, 25.0f, 50.0f, 150.0f, 0.0f };
    float min_caster_texels = 2.0f;
};

static constexpr uint32_t DEV_CASCADE_SIZE = 512;
static constexpr float DEV_CASCADE_SPLIT = 30.0f;
static constexpr float DEV_CASTER_LOD_DISTANCE = 2000.0f;

struct ParticleDraw
{
    uint32_t vertices = 0;
    uint32_t count = 0;
    uint32_t first = 0;
};

struct ParticleDraws
{
    std::vector<ParticleDraw> draws;
    bool simulated = false;
    uint32_t sim_count = 0;
    uint64_t sim_offset = 0;
};

struct FrameData
{
    std::vector<Instance> instances_scratch;
    std::vector<Transform> transforms_scratch;
    std::vector<SkinInstance> skins_scratch;
    std::vector<uint32_t> candidates;
    uint32_t instance_count = 0;
    uint32_t candidate_count = 0;
    uint32_t meshlet_ref_capacity = 0;

    static constexpr float DEFAULT_EXPOSURE = 0.5f;
    static constexpr float HDR_PAPER_NITS = 203.0f;

    DirectLight direct_light{ vec3(0.0f, -1.0f, 0.0f), 0.0f, vec3(0.0f) };
    EnvironmentSettings environment;
    float dt = 0.0f;
    float exposure = DEFAULT_EXPOSURE;
    float prev_pre_exposure = 1.0f;
    float light_reference = 0.0f;
    float night = 0.0f;

    uint32_t player_instance = UINT32_MAX;
    float player_lod_density = 0.0f;
    vec3 player_box_min = vec3(0.0f);
    vec3 player_box_max = vec3(0.0f);
    bool studio = false;
    vec3 near_field_min = vec3(0.0f);
    vec3 near_field_max = vec3(0.0f);

    float px_per_unit = 1.0f;
    float screen_px_per_unit = 1.0f;
    float aspect = 1.0f;

    vec4 sun_cascade_sphere[SUN_CASCADE_COUNT] = {};
    bool sun_cascade_render[SUN_CASCADE_COUNT] = {};
    bool plain_materials = false;
    bool reflections = true;
    bool dev = false;
    bool lit = true;
    bool irradiance = false;
    bool temporal = true;
    bool world_sdf = false;
    bool culling_frozen = false;
    bool hiz_history_valid = false;

    uint32_t output_width = 0;
    uint32_t output_height = 0;
    drivers::Upscaler upscaler = drivers::Upscaler::OFF;
    vec2 jitter_px = vec2(0.0f);
    float mip_bias = 0.0f;
    float hdr_peak = 0.0f;
    float fov_y = 1.0f;
    bool upscale_reset = true;
    float motion_blur = 0.0f;
    uint32_t motion_blur_tile = 0;
    ShadowTuning shadow;

    CameraUniform camera{};
    WindUniform wind{};

    std::vector<DebugLine> debug_lines;
    std::vector<ParticleBatch> particles;
    ParticleSim particle_sim;
    ParticleDraws particle_draws;

    struct SkinJob {
        uint32_t entity_index;
        uint32_t skin_id;
        const PoseComponent* pose;
        uint32_t mesh_index;
        bool continuous;
    };
    std::vector<SkinJob> skin_jobs;
    JointMatrices* joint_target = nullptr;
    uint32_t joint_frame = 0;

    uint32_t skin_work_capacity = 0;
    drivers::DeviceDriverVulkan::Buffer* skin_verts = nullptr;

    void reset();
};

struct RenderView
{
    static constexpr float MIN_RENDER_SCALE = 0.25f;
    static constexpr float MAX_RENDER_SCALE = 2.0f;

    FrameData frame;
    ViewCache cache;
    RenderGraph graph;
    RenderPath* path = nullptr;

    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t output_width = 0;
    uint32_t output_height = 0;
    float render_scale = 1.0f;
    drivers::Upscaler upscaler = drivers::Upscaler::OFF;
    drivers::UpscaleQuality upscale_quality = drivers::UpscaleQuality::NATIVE_AA;
    uint32_t jitter_index = 0;

    std::vector<drivers::DeviceDriverVulkan::Buffer> instance_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> candidate_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> transform_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> camera_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> direct_light_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> wind_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> skin_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> joint_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> skin_cache_headers;
    drivers::DeviceDriverVulkan::Buffer skin_verts;

    drivers::DeviceDriverVulkan::Image hiz_pyramid;
    std::vector<std::pair<uint64_t, drivers::DeviceDriverVulkan::Image>> hiz_retired;

    const Scene* _last_scene = nullptr;
    std::chrono::steady_clock::time_point last_time{};
    Camera camera;
    float lod_bias = 1.0f;
    float contrast = 1.0f;
    float motion_blur = 0.0f;
    ShadowTuning shadow;
    bool near_field_only = false;
    bool hide_sky = false;
    bool studio = false;
    bool dev = false;
    bool camera_cut_pending = true;
    bool hiz_reset_pending = true;
    bool scene_skipped = false;
};

}
