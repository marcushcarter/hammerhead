#pragma once
#include <core/debug/debug_draw.h>
#include <core/rendering/features/simulation/particle_batch.h>
#include <core/rendering/render_graph.h>
#include <core/rendering/view/entity_cache.h>
#include <core/rendering/view/frame_data.h>
#include <core/rendering/view/skin_cache.h>
#include <core/rendering/view/static_instance_cache.h>
#include <core/rendering/view/sun_shadow_cache.h>
#include <core/scene/camera.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <chrono>
#include <cstdint>
#include <glm/glm.hpp>
#include <utility>
#include <vector>

namespace hh {

using namespace glm;

struct RenderPath;
struct Scene;

struct RenderView
{
    static constexpr float MIN_RENDER_SCALE = 0.25f;
    static constexpr float MAX_RENDER_SCALE = 2.0f;

    static constexpr float DEFAULT_EXPOSURE = 0.5f;

    FrameData frame;

    StaticInstanceCache static_instances;
    EntityCache entities;
    SkinCache skins;
    SunShadowCache sun_shadows;

    RenderGraph graph;
    RenderPath* path = nullptr;

    std::vector<DebugLine> debug_lines;
    std::vector<ParticleBatch> particles;
    ParticleSim particle_sim;

    float exposure = DEFAULT_EXPOSURE;
    float light_reference = 0.0f;
    float night = 0.0f;
    float prev_pre_exposure = 1.0f;
    mat4 prev_view_proj = mat4(1.0f);
    vec2 prev_jitter = vec2(0.0f);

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
    bool glasshouse = false;
    vec2 studio_turn = vec2(0.0f);
    bool dev = false;
    bool camera_cut_pending = true;
    bool hiz_reset_pending = true;
    bool scene_skipped = false;
    bool thumbnail = false;
};

}
