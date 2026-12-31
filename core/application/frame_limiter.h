#pragma once
#include <cstdint>

namespace hh {

struct FrameLimiter
{
    static constexpr float MIN_FPS = 30.0f;

    uint64_t next = 0;

    void wait(float p_fps);
};

}
