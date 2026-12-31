#pragma once
#include <drivers/sdl/window_driver_sdl.h>
#include <core/assets/asset_store.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <drivers/vulkan/context_driver_vulkan.h>
#include <drivers/imgui/imgui_driver.h>
#include <drivers/miniaudio/audio_driver_miniaudio.h>
#include <core/rendering/renderer.h>
#include <core/animation/pose_system.h>
#include <core/project/project.h>
#include <core/scene/scene.h>
#include <core/threading/jobs.h>
#include <core/base/error.h>
#include <core/application/frame_stats.h>
#include <core/application/frame_limiter.h>
#include <core/application/load_times.h>
#include <core/application/splash_screen.h>
#include <atomic>
#include <string>
#include <filesystem>
#include <functional>
#include <chrono>

namespace hh {

struct RenderPath;

struct ApplicationCreateInfo
{
    std::string window_title;
    int width = 1280;
    int height = 720;
    bool debug = false;
};

struct BackgroundPolicy
{
    bool render_unfocused = true;
    uint32_t housekeeping_ms = 1000;
};

struct Application
{
    static constexpr uint32_t REDRAW_FRAMES = 3;

    drivers::WindowDriverSDL sdl;
    drivers::WindowDriverSDL::Window main_window;
    drivers::ContextDriverVulkan cd;
    drivers::DeviceDriverVulkan dd;
    drivers::ImGuiDriver imgui;
    drivers::AudioDriverMiniaudio audio;
    SplashScreen splash;

    LoadTimes load_times;
    std::atomic<bool> load_cancelled = false;

    bool window_focused = true;
    bool window_visible = true;
    uint32_t redraw_frames = 0;

    Renderer renderer;
    bool debug = false;
    RenderPath* render_path = nullptr;
    RenderPath* pending_render_path = nullptr;
    std::function<void()> pending_transition;
    bool screenshot_reveal = true;

    AssetStore asset_store;
    Scene scene;
    PoseSystem poses;
    Project project;
    bool paused = false;

    FrameStats frame_stats;
    FrameLimiter frame_limiter;
    std::chrono::steady_clock::time_point last_time;
    std::chrono::steady_clock::time_point background_last_tick;

    Error _initialize(const ApplicationCreateInfo& p_create_info);
    Error initialize(const ApplicationCreateInfo& p_create_info);
    void shutdown();
    void report_fatal_error(Error p_error);

    Error _load();
    Error _load_behind_splash();
    void _surface_update();
    Error _frame();
    void _update_window_state();
    Error run();

    Error project_load(const std::filesystem::path& p_root);
    void project_unload();

    Error _apply_pending_render_path();
    void render_path_request(RenderPath* p_next);
    void screenshot_request();

    bool _should_render(const BackgroundPolicy& p_policy) const { return window_visible && (window_focused || p_policy.render_unfocused || redraw_frames > 0); }

    virtual Error on_window_created() { return Error::OK; }
    virtual Error on_init() = 0;
    virtual void on_update(float p_dt) = 0;
    virtual void on_shutdown() = 0;
    virtual bool on_close_requested() { return true; }
    virtual void on_load_cancelled() {}
    virtual RenderPath* create_render_path() = 0;

    virtual bool wants_splash() const { return true; }
    virtual bool wants_docking() const { return false; }
    virtual bool wants_custom_titlebar() const { return false; }
    virtual bool should_tick_game() const { return !paused; }
    virtual bool loads_authoring_assets() const { return false; }
    virtual VsyncMode vsync_mode() const { return VsyncMode::OFF; }
    virtual bool hdr_output() const { return false; }
    virtual float fps_cap() const { return 0.0f; }
    virtual BackgroundPolicy background_policy() const { return {}; }

    virtual void on_focus_changed(bool p_focused) { (void)p_focused; }
    virtual void on_visibility_changed(bool p_visible) { (void)p_visible; }
    virtual void on_background_tick() {}

    virtual void on_simulate(float p_dt) { (void)p_dt; }
    virtual Scene& simulated_scene() { return scene; }
    virtual void update_camera(float p_dt) { (void)p_dt; }
    virtual const Camera& active_camera() const { return *scene.active_camera; }
    virtual const Scene& render_scene() const { return scene; }
    virtual bool renders_scene() const { return true; }

    virtual ~Application() = default;
};

}
