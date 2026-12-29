#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

struct WindUniform
{
    vec3 velocity;
    float gust_min;
    vec4 scroll;
    vec2 inv_tile;
    float gust_max;
    uint32_t noise_index;
    uint32_t sampler_index;
};
static_assert(sizeof(WindUniform) == 52, "WindUniform must match simulation/wind.glsl");

}
