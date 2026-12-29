#include <game/application/game_application.h>
#include <core/settings/settings_apply.h>
#include <core/io/path.h>
#include <core/io/image_io.h>
#include <core/project/project.h>
#include <core/scene/components.h>
#include <core/scene/scene_file.h>
#include <core/scene/template.h>
#include <imgui.h>
#include <windows.h>
#include <shellapi.h>
#include <filesystem>

namespace hh {

void GameApplication::_load_world()
{
    if (world_path.empty() && project.settings.start_scene.valid()) world_path = project.content_path(project.settings.start_scene, SceneFile::EXTENSION);
    if (world_path.empty()) {
        log_write("Game: no start scene is set in Project Settings, starting empty.");
        return;
    }
    template_library().index(project.content_dir);
    template_library().index(project.assets_dir);
    SceneFile file;
    if (SceneFile::read(world_path, scene, false, file) != Error::OK) log_write("Game: failed to load the scene '%s'.", world_path.string().c_str());
}

Error GameApplication::_resolve_project_root()
{
    using enum Error;
    if (!project_root.empty()) return OK;
    wchar_t exe[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    ERR_FAIL_COND_V_MSG(n == 0 || n == MAX_PATH, FAILED, "Game: GetModuleFileName failed.");
    project_root = std::filesystem::path(exe).parent_path();
    return OK;
}

Error GameApplication::on_window_created()
{
    using enum Error;

    Error err = _resolve_project_root();
    ERR_FAIL_COND_V(err != OK, err);
    err = project.load(project_root, false);
    ERR_FAIL_COND_V(err != OK, err);

    win32.window_set_title(main_window, project.window_title());
    win32.window_set_size(main_window, project.settings.width, project.settings.height);
    monitors = drivers::WindowDriverWin32::monitors();
    if (Setting* display = settings_find(&UserSettings::display); display && !monitors.empty()) {
        display->levels.clear();
        for (const drivers::WindowDriverWin32::Monitor& m : monitors) display->levels.push_back(m.name);
    }
    dev_menu.load(Paths::local_data(L"games/" + drivers::WindowDriverWin32::utf8_to_wide(project.name)) / UserSettings::FILE_NAME);
    _apply_settings(dev_menu.applied);

    std::error_code ec;
    const std::filesystem::path icon = project.icon_path();
    if (project.settings.window_icon.valid() && std::filesystem::exists(icon, ec) && win32.window_set_icon_file(main_window, icon.wstring()) != OK) {
        log_write("Game: couldn't load the window icon '%s'.", icon.string().c_str());
    }

    return OK;
}

Error GameApplication::on_init()
{
    using enum Error;

    screenshot_reveal = false;
    Error err = project_load(project_root);
    ERR_FAIL_COND_V(err != OK, err);
    _load_world();
    update_camera(0.0f);
    physics_system.renderer = &renderer;
    physics_system.project = &project;
    camera_system.physics = &physics_system;
    camera_system.renderer = &renderer;
    movement_system.physics = &physics_system;
    locomotion_system.renderer = &renderer;
    locomotion_system.project = &project;
    look_at_system.renderer = &renderer;
    session.systems = { &camera_system, &movement_system, &physics_system, &locomotion_system, &look_at_system, &camera_system.late };
    session.begin(scene, orbit_camera);
    return OK;
}

void GameApplication::_apply_settings(const UserSettings& p_settings)
{
    using Fullscreen = drivers::WindowDriverWin32::Fullscreen;
    const HMONITOR monitor = p_settings.display >= 0 && p_settings.display < (int)monitors.size() ? monitors[p_settings.display].handle : nullptr;
    switch (p_settings.screen_mode) {
        case 0: win32.window_set_fullscreen(main_window, Fullscreen::EXCLUSIVE, monitor); break;
        case 1: win32.window_set_fullscreen(main_window, Fullscreen::BORDERLESS, monitor); break;
        default:
            win32.window_set_fullscreen(main_window, Fullscreen::OFF);
            win32.window_move_to_monitor(main_window, monitor);
            break;
    }
}

void GameApplication::_apply_render_settings()
{
    settings_apply_view(dev_menu.applied, renderer.main_view);
    GameRenderPath* path = dynamic_cast<GameRenderPath*>(render_path);
    if (path) path->debug.view = (uint32_t)dev_menu.debug_view;
    settings_apply_dev(DEBUG_VIEWS[dev_menu.debug_view].dev, renderer.main_view);
}

void GameApplication::on_update(float p_dt)
{
    (void)p_dt;
    settings_detect_support(dd);
    const int screen_mode = dev_menu.applied.screen_mode;
    const int display = dev_menu.applied.display;
    if (dev_menu.draw(frame_stats)) dev_menu.close();
    if (dev_menu.applied.screen_mode != screen_mode || dev_menu.applied.display != display) _apply_settings(dev_menu.applied);
    _apply_render_settings();
    renderer.request_size(main_window.width, main_window.height);
    if (frame_stats.frame_avg > 0.0f && frame_stats.frame_avg != title_frame_avg) {
        title_frame_avg = frame_stats.frame_avg;
        char title[256];
        std::snprintf(title, sizeof(title), "%s - %.2f ms (%.0f fps)", project.window_title().c_str(), title_frame_avg, 1000.0f / title_frame_avg);
        win32.window_set_title(main_window, title);
    }
}

void GameApplication::on_simulate(float p_dt)
{
    ImGuiIO& io = ImGui::GetIO();
    const bool focused = win32.window_is_focused(main_window);
#if APP_DEV_TOOLS
    if (focused && ImGui::IsKeyPressed(MENU_KEY, false)) {
        if (!dev_menu.open) dev_menu.show();
        else dev_menu.close();
    }
#endif
    const bool want_capture = focused && !dev_menu.open && !splash.active;
    if (mouse_captured && !want_capture) {
        cursor_lock.end();
        mouse_captured = false;
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
    }
    if (!mouse_captured && want_capture) {
        cursor_lock.begin_at(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
        mouse_captured = true;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
    }
    float dx = 0.0f;
    float dy = 0.0f;
    if (mouse_captured) {
        cursor_lock.take_delta(dx, dy);
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }
    session.input.read(mouse_captured, vec2(dx, dy), p_dt);
    session.update(p_dt);
}

void GameApplication::update_camera(float )
{    
    vec3 target = vec3(0.0f, 1.0f, 0.0f);
    float radius = 3.0f;
    float height = 1.0f;
    float angle = 0.0f;

    const vec3 eye = target + vec3(radius * std::cos(angle), height, -radius * std::sin(angle));
    orbit_camera.position = eye;
    orbit_camera.rotation = quatLookAt(normalize(target - eye), vec3(0.0f, 1.0f, 0.0f));
}

void GameApplication::on_shutdown()
{
    if (mouse_captured) cursor_lock.end();
    session.end();
}

}
