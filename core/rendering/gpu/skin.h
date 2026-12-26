#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

static constexpr uint32_t MAX_SKINNED_INSTANCES = 4u * 1024;
static constexpr uint32_t MAX_SKIN_JOINTS = 64u * 1024;
static constexpr uint32_t MAX_SKIN_VERTICES = 2u * 1024 * 1024;

struct SkinInstance
{
    vec3 box_min;
    uint32_t joint_base;
    vec3 box_extent;
    uint32_t joint_count;
    uint32_t instance_id;
    uint32_t vertex_base;
    uint32_t vertex_capacity;
    uint32_t slot;
    uint32_t morphs;
    uint32_t morph_base;
    uint32_t face;
    uint32_t box_base;
    uint32_t hair_base;
    uint32_t shadow_base;
    uint32_t shadow_box_base;
};
static_assert(sizeof(SkinInstance) == 76, "SkinInstance layout changed");
inline constexpr uint32_t SKIN_VIEW_SPLIT = 0x80000000u;
inline constexpr uint32_t SKIN_DISCONTINUOUS = 0x40000000u;
inline constexpr uint32_t SKIN_SLOT_NONE = 0xFFFFFFFFu;
inline constexpr uint32_t MORPH_NONE = 0xFFFFFFFFu;
inline constexpr uint32_t SKIN_HAIR_NONE = 0xFFFFFFFFu;
inline constexpr uint32_t HAIR_POINTS_PER_JOINT = 3;
inline constexpr uint32_t MORPHS_PER_JOINT = 12;
inline constexpr uint32_t SKIN_BOX_WORDS = 2;

struct SkinState
{
    vec3 lo;
    uint32_t frame;
    vec3 extent;
    uint32_t lod;
    uint32_t shadow_lod;
};
static_assert(sizeof(SkinState) == 36, "SkinState must match the GPU SkinState");

struct SkinCacheHeader
{
    uint32_t frame;
    uint32_t parity;
    uint32_t vertex_capacity;
    uint32_t _pad;
    uint64_t positions;
    uint64_t normals;
    uint64_t states;
};
inline constexpr uint64_t SKIN_POSITIONS_BYTES = 2ull * MAX_SKIN_VERTICES * 2 * sizeof(uint32_t);
inline constexpr uint64_t SKIN_NORMALS_BYTES = (uint64_t)MAX_SKIN_VERTICES * sizeof(uint32_t);
inline constexpr uint64_t SKIN_STATES_BYTES = 2ull * MAX_SKINNED_INSTANCES * sizeof(SkinState);
inline constexpr uint64_t SKIN_VERTS_BYTES = SKIN_POSITIONS_BYTES + SKIN_NORMALS_BYTES + SKIN_STATES_BYTES;

struct JointMatrices
{
    vec4 curr[3];
    vec4 prev[3];
};
static_assert(sizeof(JointMatrices) == 96, "JointMatrices layout changed");

}
