#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

static constexpr uint32_t MAX_INSTANCES = 64u * 1024;
static constexpr uint32_t MAX_MESHLET_REFS = (1u << 22) - 1;

static constexpr uint32_t SKIN_NONE = 0xFFFFFFFFu;
static constexpr uint32_t INSTANCE_FLAG_PLAYER = 1u << 0;
static constexpr uint32_t INSTANCE_FLAG_TERRAIN_MESH = 1u << 1;

struct Instance
{
    uint32_t mesh_id;
    uint32_t transform_id;
    uint32_t entity_id;
    uint32_t slot_base;
    uint32_t skin_id = SKIN_NONE;
    uint32_t flags = 0;
    uint32_t tint = 0xFFFFFFFFu;
};

inline uint32_t instance_tint(const vec4& p_tint)
{
    const vec4 c = glm::clamp(p_tint, vec4(0.0f), vec4(1.0f)) * 255.0f + 0.5f;
    return (uint32_t)c.x | ((uint32_t)c.y << 8) | ((uint32_t)c.z << 16) | ((uint32_t)c.w << 24);
}

struct Transform
{
    mat4 prev_mtx;
    mat4 curr_mtx;
};

}
