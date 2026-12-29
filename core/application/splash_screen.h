#pragma once
#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/base/error.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace hh {

struct SplashBubble
{
    float x = 0.0f;
    float y = 0.0f;
    float radius_x = 0.0f;
    float radius_y = 0.0f;
    float angle = 0.0f;
};

struct SplashScreen
{
    static constexpr float LOGO_SECONDS = 3.15f;
    static constexpr float FADE_SECONDS = 0.35f;
    static constexpr float PAUSE_SECONDS = 0.5f;
    static constexpr float ZOOM_SECONDS = 3.6f;
    static constexpr float MAX_STEP_SECONDS = 0.05f;
    static constexpr float FRAME_SECONDS = 1.0f / 60.0f;
    static constexpr uint32_t MAX_HEIGHT = 1080;
    static constexpr uint32_t FRAME_COUNT = 3;
    static constexpr uint32_t MIP_COUNT = 6;
    static constexpr uint32_t MAX_BUBBLES = 256;

    using Clock = std::chrono::steady_clock;

    struct Push {
        uint64_t bubbles = 0;
        float half_view[2]{};
        float text_half[2]{};
        float slab_half[2]{};
        float time = 0.0f;
        float beam = 0.0f;
        float liquid = 0.0f;
        float fill = 0.0f;
        float letter = 0.0f;
        float zoom = 1.0f;
        float fade = 1.0f;
        float blur = 0.0f;
        float bloom = 0.0f;
        float fringe = 0.0f;
        uint32_t images[3]{};
        uint32_t sampler_index = 0;
        uint32_t encode = 0;
        float button[2]{};
        float glyph = 0.0f;
        uint32_t hover = 0;
        float width = 0.0f;
    };

    struct Target {
        drivers::DeviceDriverVulkan::Image image;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
    };

    struct Frame {
        drivers::DeviceDriverVulkan::CommandPool pool;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        drivers::DeviceDriverVulkan::Buffer bubbles;
    };

    bool active = false;
    std::thread thread;
    std::atomic<bool> quit = false;
    std::atomic<bool> attached = false;
    std::atomic<bool> loaded = false;
    std::atomic<bool> finished = false;
    std::atomic<uint32_t> hover = 0;
    float button_w = 0.0f;
    float button_h = 0.0f;
    float button_glyph = 0.0f;
    bool failed = false;
    bool ending = false;
    float ending_time = 0.0f;
    HANDLE timer = nullptr;
    Clock::time_point last;
    Clock::time_point next_frame;
    float time = 0.0f;

    drivers::DeviceDriverVulkan* dd = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    VkRenderPass clear_pass = VK_NULL_HANDLE;
    Frame frames[FRAME_COUNT];
    uint32_t frame_index = 0;
    Target field;
    Target scene;
    Target mips[MIP_COUNT];
    Target glow[MIP_COUNT - 1];
    drivers::DeviceDriverVulkan::Image text;
    drivers::DeviceDriverVulkan::Sampler sampler;
    drivers::DeviceDriverVulkan::Pipeline bubble_pipe;
    drivers::DeviceDriverVulkan::Pipeline water_pipe;
    drivers::DeviceDriverVulkan::Pipeline down_pipe;
    drivers::DeviceDriverVulkan::Pipeline up_pipe;
    drivers::DeviceDriverVulkan::Pipeline final_pipe;
    std::vector<SplashBubble> bubbles;
    float text_half_w = 0.0f;
    float text_half_h = 0.0f;
    float slab_half_w = 0.0f;

    void _run();
    void _advance();
    void _sleep(float p_seconds);

    Error _create_text();
    Error _create_target(Target& r_target, const char* p_name, uint32_t p_width, uint32_t p_height);
    drivers::DeviceDriverVulkan::Pipeline _create_pipeline(const wchar_t* p_vert, const wchar_t* p_frag, const char* p_name, VkRenderPass p_pass, bool p_strip, const VkPipelineColorBlendAttachmentState* p_blend);
    Error _create_pipelines();
    Error _create_output();
    Error _create_targets();
    void _free_target(Target& r_target);
    void _free_targets();
    Error _create_resources();
    void _free_resources();

    void _update_bubbles(float p_time);
    void _add_bubble(float p_x, float p_y, float p_radius, float p_stretch, float p_angle);
    void _begin_target(VkCommandBuffer p_cmd, Target& r_target);
    void _end_target(VkCommandBuffer p_cmd, Target& r_target);
    void _pass(VkCommandBuffer p_cmd, const drivers::DeviceDriverVulkan::Pipeline& p_pipe, Push& r_push);
    void _record_image(VkCommandBuffer p_cmd, Frame& r_frame, Push& r_push);
    void _record_output(VkCommandBuffer p_cmd, Push& r_push);
    bool _draw();

    bool playing() const { return active && attached && !finished; }

    void open();
    Error attach(drivers::DeviceDriverVulkan& r_dd);
    void stop_thread();
    void _frame();
    void close();

    ~SplashScreen();
};

}
