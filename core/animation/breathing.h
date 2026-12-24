#pragma once
#include <array>
#include <cstdint>
#include <random>

namespace hh {

struct Breathing
{
    enum Level : uint32_t { CALM, NORMAL, DEEP, HEAVY, LEVEL_COUNT };
    static const std::array<const char*, LEVEL_COUNT> LEVEL_NAMES;

    static constexpr float SETTLE_RATE = 1.3f;
    static constexpr float VARIATION = 0.12f;

    Level level = NORMAL;
    float chest = 0.0f;
    float inhale = 0.0f;
    float effort = 0.0f;

    float _phase = 0.0f;
    float _rate = 0.0f;
    float _depth = 0.0f;
    float _share = 0.0f;
    float _size = 1.0f;

    void advance(float p_dt, std::mt19937& r_random);
};

}
