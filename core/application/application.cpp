#include <core/application/application.h>
#include <core/rendering/render_path/render_path.h>
#include <core/debug/debug_draw.h>
#include <core/physics/physics_world.h>
#include <core/io/path.h>
#include <core/version.h>
#include <imgui.h>
#include <windows.h>
#include <cfloat>
#include <chrono>
#include <fstream>
#include <thread>

namespace hh {

Error Application::_initialize(const ApplicationCreateInfo& p_create_info)
{
    using enum Error;

    load_times.step("Window");
    cpu_profiler().enabled = false;

    Error err = sdl.initialize();
    ERR_FAIL_COND_V(err != OK, err);
    drivers::WindowDriverSDL::WindowCreateInfo window_ci;
    window_ci.title = p_create_info.window_title;
    window_ci.width = p_create_info.width;
    window_ci.height = p_create_info.height;
    window_ci.frame = wants_custom_titlebar() ? drivers::WindowDriverSDL::Frame::CUSTOM : drivers::WindowDriverSDL::Frame::SYSTEM;
    window_ci.imgui = true;
    err = sdl.window_create(main_window, window_ci);
    ERR_FAIL_COND_V(err != OK, err);
    // sdl.window_set_minimum_size(main_window, 900, 600);

    err = on_window_created();
    ERR_FAIL_COND_V(err != OK, err);
    if (wants_splash()) splash.open();
    debug = p_create_info.debug;
    return splash.active ? _load_behind_splash() : _load();
}

Error Application::_load()
{
    using enum Error;

    load_times.step("Vulkan");
    cd.validation = debug;
    Error err = cd.full_initialize(main_window.handle);
    ERR_FAIL_COND_V(err != OK, err);

    err = dd.initialize(cd, cd.optimal_device_index, 3);
    ERR_FAIL_COND_V(err != OK, err);

    load_times.step("Splash");
    if (splash.active) {
        _surface_update();
        dd.swapchain_update();
        splash.attach(dd);
    }

    load_times.step("Renderer");
    err = renderer.initialize(dd);
    ERR_FAIL_COND_V(err != OK, err);
    asset_store.gpu = &renderer.resources;
    renderer.main_view.graph.breadcrumbs = debug;

    err = scene.initialize();
    ERR_FAIL_COND_V(err != OK, err);

    load_times.step("ImGui");
    drivers::ImGuiDriverCreateInfo imgui_ci{};
    imgui_ci.window = main_window.handle;
    imgui_ci.instance = cd.instance;
    imgui_ci.physical_device = dd.physical_device;
    imgui_ci.device = dd.device;
    imgui_ci.queue_family = cd.graphics_queue_family;
    imgui_ci.queue = dd.queue_families[cd.graphics_queue_family][0].queue;
    imgui_ci.submission = &dd.submission;
    imgui_ci.image_count = renderer.frame_count;
    imgui_ci.render_pass = dd.swapchain.render_pass;
    imgui_ci.sampler = dd.default_sampler.sampler;
    imgui_ci.enable_docking = wants_docking();
    err = imgui.initialize(imgui_ci);
    ERR_FAIL_COND_V(err != OK, err);

    load_times.step("Render path");
    render_path = create_render_path();
    render_path->ctx = renderer.make_context();
    render_path->ctx.imgui = &imgui;
    renderer.main_view.path = render_path;
    err = render_path->create_resources();
    ERR_FAIL_COND_V(err != OK, err);

    load_times.step("Setup");
    err = on_init();
    ERR_FAIL_COND_V(err != OK, err);

    frame_stats.initialize(sdl.window_refresh_rate(main_window));
    err = frame_limiter.initialize();
    ERR_FAIL_COND_V(err != OK, err);

    if (splash.active) {
        err = renderer.offscreen_begin();
        ERR_FAIL_COND_V(err != OK, err);
    } else {
        sdl.window_set_cloaked(main_window, true);
        sdl.window_show(main_window);
    }
    last_time = std::chrono::steady_clock::now();
    load_times.step("First frames");
    for (uint32_t i = 0; i < REDRAW_FRAMES && !load_cancelled; i++) {
        if (!splash.active) sdl.poll_events();
        err = _frame();
        ERR_FAIL_COND_V(err != OK, err);
    }
    if (!splash.active) sdl.window_set_cloaked(main_window, false);
    load_times.finish();
    return OK;
}

Error Application::_load_behind_splash()
{
    using Driver = drivers::WindowDriverSDL;

    if (main_window.frame == Driver::Frame::CUSTOM) {
        splash.button_w = (float)Driver::LOADING_BUTTON_WIDTH;
        splash.button_h = (float)Driver::LOADING_BUTTON_HEIGHT;
        splash.button_glyph = (float)Driver::LOADING_BUTTON_GLYPH;
    }
    sdl.window_loading_begin(main_window);

    Error err = Error::OK;
    bool adopted = false;
    job_system().main_release();
    std::thread loader([&] {
        adopted = job_system().main_adopt();
        err = adopted ? _load() : Error::FAILED;
        if (adopted) job_system().main_release();
        splash.loaded = true;
    });

    for (;;) {
        sdl.poll_events();
        sdl.window_loading_update(main_window, !splash.attached);
        splash.hover = (uint32_t)main_window.loading_hover;
        if (!load_cancelled && sdl.window_should_close(main_window)) {
            load_cancelled = true;
            splash.muted = true;
            sdl.window_hide(main_window);
            on_load_cancelled();
        }
        if (splash.loaded && (load_cancelled || err != Error::OK || !splash.playing())) break;
        sdl.wait_events(16);
    }
    loader.join();
    adopted = job_system().main_adopt();

    splash.stop_thread();
    renderer.offscreen_end();
    sdl.window_loading_end(main_window);
    if (ImGui::GetCurrentContext()) {
        ImGui::GetIO().ClearEventsQueue();
        ImGui::GetIO().ClearInputKeys();
    }
    splash.close();
    last_time = std::chrono::steady_clock::now();
    ERR_FAIL_COND_V_MSG(!adopted, Error::FAILED, "Couldn't hand the job system back to the main thread.");
    return err;
}

void Application::_surface_update()
{
    cd.surface_set_vsync_mode(vsync_mode());
    cd.surface_set_hdr(hdr_output());
    cd.surface_set_size(main_window.width, main_window.height);
}

Error Application::initialize(const ApplicationCreateInfo& p_create_info)
{
    using enum Error;

    log_write("\n\n%s v%s.stable.official - https://ballisticgames.ca", APP_VERSION_NAME, APP_VERSION_NUMBER);

    if (p_create_info.debug) log_write("Debug launch: Vulkan validation, breadcrumbs and frame stats on.");
    cpu_profiler().initialize();

    Error err = job_system().initialize();
    ERR_FAIL_COND_V(err != OK, err);

    err = physics_initialize();
    if (err != OK) {
        job_system().shutdown();
        return err;
    }

    err = _initialize(p_create_info);
    if (err != OK) {
        splash.close();
        physics_shutdown();
        job_system().shutdown();
    }
    return err;
}

void Application::shutdown()
{
    splash.close();
    physics_shutdown();
    job_system().shutdown();

    dd.device_wait_idle();

    project_unload();
    scene.shutdown();

    if (render_path) {
        render_path->destroy_resources();
        delete render_path;
        render_path = nullptr;
        renderer.main_view.path = nullptr;
    }
    delete pending_render_path;
    pending_render_path = nullptr;
    pending_transition = nullptr;

    imgui.shutdown();
    renderer.shutdown();
    dd.shutdown();
    cd.shutdown();

    sdl.window_free(main_window);
    sdl.shutdown();

    frame_limiter.shutdown();
    cpu_profiler().shutdown();
}

Error Application::_frame()
{
    using enum Error;

    CpuProfiler& cpu = cpu_profiler();
    cpu.begin_frame(renderer.frame_number);
    frame_stats.update(cpu, renderer.gpu_frame_ms);

    cpu.zone_begin("Swapchain");
    Error err = _apply_pending_render_path();
    if (err != OK) {
        cpu.zone_end();
        return err;
    }
    if (!renderer.offscreen) _surface_update();
    const bool swapchain_ok = renderer.offscreen || dd.swapchain_update() == OK;
    if (swapchain_ok) renderer.apply_pending_size();
    cpu.zone_end();
    if (!swapchain_ok) return OK;

    cpu.zone_begin("Wait GPU");
    err = renderer.acquire_frame();
    cpu.zone_end();
    ERR_FAIL_COND_V(err != OK, err);

    auto now = std::chrono::steady_clock::now();
    double delta = std::chrono::duration<double>(now - last_time).count();
    last_time = now;
    if (delta > 0.25) delta = 0.25;

    if (!sdl.window_is_focused(main_window)) ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);

    cpu.zone_begin("ImGui Begin");
    imgui.begin_frame(renderer.frame_number, renderer.frame_count, renderer.resize_epoch);
    cpu.zone_end();

    const bool draw_scene = renders_scene();

    cpu.zone_begin("Simulate");
    on_simulate((float)delta);
    cpu.zone_end();

    cpu.zone_begin("Camera");
    update_camera((float)delta);
    renderer.set_camera(active_camera());
    cpu.zone_end();

    if (draw_scene && &render_scene() == &simulated_scene()) {
        cpu.zone_begin("Poses");
        poses.update(simulated_scene(), asset_store);
        cpu.zone_end();
    }

    cpu.zone_begin("Wait Image");
    err = renderer.acquire_wait();
    cpu.zone_end();
    ERR_FAIL_COND_V(err != OK, err);
    if (!renderer.frame_acquired) {
        ImGui::EndFrame();
        return OK;
    }

    cpu.zone_begin("Frame Build");
    err = renderer.begin_frame(render_scene(), draw_scene);
    cpu.zone_end();
    ERR_FAIL_COND_V(err != OK, err);

    cpu.zone_begin("Graph Build");
    render_path->build(renderer.main_view.graph, draw_scene);
    cpu.zone_end();

    cpu.zone_begin("Graph Compile");
    err = renderer.compile();
    cpu.zone_end();
    ERR_FAIL_COND_V_MSG(err != OK, err, "Render graph compile failed (transient allocation).");

    cpu.zone_begin("Editor");
    on_update((float)delta);
    scene.deferred_flush();
    cpu.zone_end();

    cpu.zone_begin("ImGui Render");
    imgui.render();
    cpu.zone_end();

    debug_draw().consume(renderer.main_view.debug_lines, (float)delta);

    cpu.zone_begin("Graph Execute");
    err = renderer.record();
    cpu.zone_end();
    ERR_FAIL_COND_V(err != OK, err);

    cpu.zone_begin("Queue Frame");
    err = renderer.end_frame();
    cpu.zone_end();
    ERR_FAIL_COND_V(err != OK, err);

    cpu.zone_begin("End Frame");
    imgui.end_frame(renderer.frame_number);
    cpu.zone_end();

    return OK;
}

void Application::_update_window_state()
{
    const bool focused = sdl.window_is_focused(main_window);
    const bool visible = sdl.window_is_visible(main_window);
    const bool focus_gained = sdl.window_consume_focus_gained(main_window);
    const bool regained = (focused && !window_focused) || (visible && !window_visible) || (focus_gained && focused);

    if (regained) last_time = std::chrono::steady_clock::now();
    if (sdl.window_consume_resized(main_window)) redraw_frames = REDRAW_FRAMES;
    if (focused != window_focused) {
        window_focused = focused;
        on_focus_changed(focused);
    }
    if (visible != window_visible) {
        window_visible = visible;
        if (visible) redraw_frames = REDRAW_FRAMES;
        on_visibility_changed(visible);
    }
}

Error Application::run()
{
    using enum Error;

    CpuProfiler& cpu = cpu_profiler();
    last_time = std::chrono::steady_clock::now();
    background_last_tick = last_time;
    window_focused = sdl.window_is_focused(main_window);
    window_visible = sdl.window_is_visible(main_window);

    Error err = OK;
    sdl.on_window_moving = [&] {
        if (err != OK) return;
        const float cap = fps_cap();
        if (cap > 0.0f) frame_limiter.wait(cap);
        err = _frame();
    };
    while (!load_cancelled) {
        const BackgroundPolicy policy = background_policy();

        if (_should_render(policy)) {
            const float cap = fps_cap();
            if (cap > 0.0f) {
                cpu.zone_begin("Frame Limiter", CpuProfiler::FLAG_WAIT);
                frame_limiter.wait(cap);
                cpu.zone_end();
            }
            sdl.poll_events();
        } else {
            const auto elapsed = std::chrono::steady_clock::now() - background_last_tick;
            const auto remaining = std::chrono::milliseconds(policy.housekeeping_ms) - std::chrono::ceil<std::chrono::milliseconds>(elapsed);
            cpu.zone_begin("Background Wait", CpuProfiler::FLAG_WAIT);
            sdl.wait_events(remaining.count() > 0 ? (uint32_t)remaining.count() : 0u);
            cpu.zone_end();
        }
        if (err != OK) break;
        if (sdl.window_should_close(main_window)) {
            if (on_close_requested()) break;
            sdl.window_cancel_close(main_window);
        }

        _update_window_state();
        if (!_should_render(policy)) {
            const auto now = std::chrono::steady_clock::now();
            if (now - background_last_tick >= std::chrono::milliseconds(policy.housekeeping_ms)) {
                background_last_tick = now;
                on_background_tick();
            }
            continue;
        }
        if (redraw_frames > 0) redraw_frames--;

        err = _frame();
        if (err != OK) break;
    }
    sdl.on_window_moving = nullptr;

    dd.device_wait_idle();
    on_shutdown();
    shutdown();
    return err;
}

void Application::report_fatal_error(Error p_error)
{
    log_write("[Hammerhead] Fatal error: %s", error_names[static_cast<size_t>(p_error)]);

    const std::filesystem::path dir = Paths::logs();
    if (dir.empty()) return;

    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf_s(name, L"crash_%04hu-%02hu-%02hu_%02hu-%02hu-%02hu.txt", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const std::filesystem::path file = dir / name;

    const std::string text = log_sink().to_string();
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();

    Paths::reveal_in_explorer(file);
}

Error Application::project_load(const std::filesystem::path &p_root)
{
    using enum Error;

    load_times.step("Project");
    const bool authoring = loads_authoring_assets();
    Error err = project.load(p_root, authoring);
    ERR_FAIL_COND_V(err != OK, err);
    load_times.step("Content");
    renderer.load();
    asset_store.load(project.content_dir, authoring ? project.assets_dir : std::filesystem::path{});
    poses.clear();
    err = scene.load();
    ERR_FAIL_COND_V(err != OK, err);
    load_times.step("Setup");

    log_write("Project loaded: %s (%s)", project.name.c_str(), p_root.string().c_str());

    return OK;
}

void Application::project_unload()
{
    dd.device_wait_idle();
    scene.unload();
    poses.clear();
    asset_store.clear();
    renderer.unload();
    project.unload();
}

Error Application::_apply_pending_render_path()
{
    using enum Error;
    if (!pending_render_path) return OK;

    dd.device_wait_idle();

    if (pending_transition) { pending_transition(); pending_transition = nullptr; }

    renderer.resize_epoch++;

    if (render_path) {
        render_path->destroy_resources();
        delete render_path;
    }

    render_path = pending_render_path;
    pending_render_path = nullptr;
    render_path->ctx = renderer.make_context();
    render_path->ctx.imgui = &imgui;
    renderer.main_view.path = render_path;
    Error err = render_path->create_resources();
    ERR_FAIL_COND_V_MSG(err != OK, err, "Application: render path create_resources failed.");
    dd.pipeline_cache_save();
    return OK;
}

void Application::render_path_request(RenderPath* p_next)
{
    delete pending_render_path;
    pending_render_path = p_next;
}

void Application::screenshot_request()
{
    if (!render_path) return;
    render_path->screenshot.reveal = screenshot_reveal;
    render_path->screenshot.requested = true;
}

}
