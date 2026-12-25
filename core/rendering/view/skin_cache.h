#pragma once
#include <core/rendering/gpu/skin.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace hh {

using namespace glm;

struct SkinAllocation
{
    static constexpr uint32_t JOINT_FRAMES = 4;

    uint32_t joint_base = UINT32_MAX;
    uint32_t joint_size = 0;
    uint64_t written_curr[JOINT_FRAMES] = { UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX };
    uint64_t written_prev[JOINT_FRAMES] = { UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX };
    uint32_t vertex_base = UINT32_MAX;
    uint32_t vertex_size = 0;
    uint32_t slot = UINT32_MAX;
};

struct SkinCache
{
    std::vector<uvec2> joint_free;
    uint32_t joint_top = 0;
    bool joints_full = false;

    std::vector<uvec2> vertex_free;
    uint32_t vertex_top = 0;
    std::vector<uint32_t> slot_free;
    uint32_t slot_top = 0;

    uint32_t frame = 2;
    bool states_clear = true;

    bool joint_alloc(SkinAllocation& r_skin, uint32_t p_count);
    bool vertex_alloc(SkinAllocation& r_skin, uint32_t p_count);
    void release(SkinAllocation& r_skin);
    void clear();
};

}
