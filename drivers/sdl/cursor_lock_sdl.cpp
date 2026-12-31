#include <drivers/sdl/cursor_lock_sdl.h>
#include <SDL3/SDL.h>
#include <imgui.h>

namespace hh::drivers {

static float g_motion_dx = 0.0f;
static float g_motion_dy = 0.0f;

void CursorLockSDL::on_motion(float p_dx, float p_dy)
{
    g_motion_dx += p_dx;
    g_motion_dy += p_dy;
}

void CursorLockSDL::_lock()
{
    if (window) SDL_SetWindowRelativeMouseMode(window, true);
    g_motion_dx = 0.0f;
    g_motion_dy = 0.0f;
    active = true;
}

void CursorLockSDL::begin()
{
    window = SDL_GetKeyboardFocus();
    SDL_GetMouseState(&anchor_x, &anchor_y);
    _lock();
}

void CursorLockSDL::begin_at(float p_client_x, float p_client_y)
{
    window = SDL_GetKeyboardFocus();
    anchor_x = p_client_x;
    anchor_y = p_client_y;
    if (window) SDL_WarpMouseInWindow(window, anchor_x, anchor_y);
    ImGui::GetIO().AddMousePosEvent(anchor_x, anchor_y);
    _lock();
}

void CursorLockSDL::end(float p_offset_x, float p_offset_y)
{
    if (!active) return;
    if (window) {
        SDL_SetWindowRelativeMouseMode(window, false);
        SDL_WarpMouseInWindow(window, anchor_x + p_offset_x, anchor_y + p_offset_y);
    }
    window = nullptr;
    active = false;
}

void CursorLockSDL::take_delta(float& r_dx, float& r_dy)
{
    r_dx = 0.0f;
    r_dy = 0.0f;
    if (!active) return;
    if (!window) {
        window = SDL_GetKeyboardFocus();
        if (window) _lock();
    }
    r_dx = g_motion_dx;
    r_dy = g_motion_dy;
    g_motion_dx = 0.0f;
    g_motion_dy = 0.0f;
}

}
