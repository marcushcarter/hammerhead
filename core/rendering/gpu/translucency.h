#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

struct TranslucentInstance
{
    mat4 model;
    uint32_t mesh;
    uint32_t slot_base;
    uint32_t skin_id;
    uint32_t tint;
    float lod_density;
    float opacity;
    uint32_t flags;
    uint32_t nearest;
};
static_assert(sizeof(TranslucentInstance) == 96, "TranslucentInstance must match the GPU TranslucentInstance");

}
