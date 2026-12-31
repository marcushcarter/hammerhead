#pragma once

struct SDL_Window;

namespace hh::drivers {

struct CursorLockSDL
{
    SDL_Window* window = nullptr;
    float anchor_x = 0.0f;
    float anchor_y = 0.0f;
    bool active = false;

    static void on_motion(float p_dx, float p_dy);

    void _lock();
    void begin();
    void begin_at(float p_client_x, float p_client_y);
    void end(float p_offset_x = 0.0f, float p_offset_y = 0.0f);
    void take_delta(float& r_dx, float& r_dy);
};

}
