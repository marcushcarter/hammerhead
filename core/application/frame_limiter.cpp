#include <core/application/frame_limiter.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>

namespace hh {

void FrameLimiter::wait(float p_fps)
{
    if (p_fps <= 0.0f) return;
    const uint64_t period = (uint64_t)((double)SDL_NS_PER_SECOND / (double)std::max(p_fps, MIN_FPS));
    const uint64_t now = SDL_GetTicksNS();
    if (now < next) SDL_DelayPrecise(next - now);
    next = std::max(next + period, SDL_GetTicksNS());
}

}
