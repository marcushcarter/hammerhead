#pragma once
#include <core/application/application.h>
#include <core/rendering/render_path/game_render_path.h>
#include <game/application/dev_menu.h>
#include <core/game/game_session.h>
#include <core/game/physics_system.h>
#include <core/game/camera_system.h>
#include <core/game/locomotion_system.h>
#include <core/game/look_at_system.h>
#include <core/game/movement_system.h>
#include <drivers/windows/cursor_lock_win32.h>
#include <imgui.h>
#include <filesystem>
#include <string>
#include <vector>

namespace hh {

struct GameApplication : Application
{
    std::filesystem::path project_root;
    std::filesystem::path world_path;
    float title_frame_avg = 0.0f;
    bool started_by_editor = false;
    
    Camera orbit_camera;
    GameSession session;
    PhysicsSystem physics_system;
    CameraSystem camera_system;
    MovementSystem movement_system;
    LocomotionSystem locomotion_system;
    LookAtSystem look_at_system;
    drivers::CursorLockWin32 cursor_lock;
    static constexpr ImGuiKey MENU_KEY = ImGuiKey_Insert;
    bool mouse_captured = false;
    DevMenu dev_menu;
    std::vector<drivers::WindowDriverWin32::Monitor> monitors;

    void _load_world();
    void _apply_settings(const UserSettings& p_settings);
    void _apply_render_settings();

    Error _resolve_project_root();
    Error on_window_created() override;
    Error on_init() override;
    void on_update(float p_dt) override;
    void on_shutdown() override;

    SplashMode splash_mode() const override { return started_by_editor ? SplashMode::NONE : SplashMode::FULL; }
    bool wants_docking() const override { return false; }
    VsyncMode vsync_mode() const override { return dev_menu.applied.vsync ? VsyncMode::ON : VsyncMode::OFF; }
    bool hdr_output() const override { return settings_get(dev_menu.applied, &UserSettings::hdr) != 0; }
    RenderPath* create_render_path() override { return new GameRenderPath(); }

    void on_simulate(float p_dt) override;
    void update_camera(float p_dt) override;
    const Camera& active_camera() const override { return session.active() ? session.camera : orbit_camera; }
};

}
