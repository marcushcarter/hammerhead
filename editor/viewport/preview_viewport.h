#pragma once
#include <core/debug/debug_draw.h>
#include <editor/viewport/orbit_camera.h>
#include <editor/application/editor_context.h>
#include <drivers/sdl/cursor_lock_sdl.h>
#include <imgui.h>
#include <functional>

namespace hh {

struct PreviewViewport
{
    std::function<void(DebugDraw&)> debug_lines;

    bool allow_grid = true;
    ImVec2 view_size = ImVec2(0.0f, 0.0f);
    bool hovered = false;

    OrbitDrag drag;
    drivers::CursorLockSDL cursor_lock;
    OrbitCamera::Input camera_input;

    void input(ImVec2 p_min, ImVec2 p_max);
    void draw(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max);
    void release();
};

}
