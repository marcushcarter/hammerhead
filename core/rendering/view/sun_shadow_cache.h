#pragma once
#include <core/rendering/gpu/direct_light.h>
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

struct SunShadowCache
{
    struct Cascade {
        mat4 view_proj = mat4(1.0f);
        vec4 params = vec4(0.0f);
        vec4 planes[SUN_CASCADE_MAX_PLANES] = {};
        uint32_t plane_count = 0;
        vec4 sphere = vec4(0.0f);
        vec3 sun = vec3(0.0f);
        uint64_t frame = 0;
        uint32_t size = 0;
        bool valid = false;
        bool history = false;
    };
    Cascade cascades[SUN_CASCADE_COUNT];
    uint64_t frame = 0;
};

}
