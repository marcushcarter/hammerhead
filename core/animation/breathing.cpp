#include <core/animation/breathing.h>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <cmath>
#include <iterator>

namespace hh {

struct BreathingShape { float breaths_per_minute; float depth; float inhale_share; float effort; };

static constexpr BreathingShape BREATHING_SHAPES[] = {
    { 9.0f, 0.65f, 0.42f, 0.0f },
    { 14.0f, 1.0f, 0.45f, 0.0f },
    { 12.0f, 2.0f, 0.45f, 0.25f },
    { 36.0f, 2.8f, 0.46f, 1.0f },
};
static_assert(std::size(BREATHING_SHAPES) == Breathing::LEVEL_COUNT);

const std::array<const char*, Breathing::LEVEL_COUNT> Breathing::LEVEL_NAMES = { "Calm", "Normal", "Deep", "Heavy" };

void Breathing::advance(float p_dt, std::mt19937& r_random)
{
    const BreathingShape& shape = BREATHING_SHAPES[level];
    const float settle = _rate > 0.0f ? 1.0f - std::exp(-p_dt * SETTLE_RATE) : 1.0f;
    _rate = glm::mix(_rate, shape.breaths_per_minute / 60.0f, settle);
    _depth = glm::mix(_depth, shape.depth, settle);
    _share = glm::mix(_share, shape.inhale_share, settle);
    effort = glm::mix(effort, shape.effort, settle);

    _phase += p_dt * _rate;
    if (_phase >= 1.0f) {
        _phase -= std::floor(_phase);
        _size = std::uniform_real_distribution<float>(1.0f - VARIATION, 1.0f + VARIATION)(r_random);
    }
    const float turn = _phase < _share ? _phase / _share : 1.0f + (_phase - _share) / (1.0f - _share);
    inhale = 0.5f - 0.5f * std::cos(turn * glm::pi<float>());
    chest = _depth * (2.0f * inhale * _size - 1.0f);
}

}
