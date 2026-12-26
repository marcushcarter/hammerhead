#pragma once
#include <core/assets/guid.h>
#include <core/rendering/view/skin_cache.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace hh {

using namespace glm;

struct EntityCache
{
    struct Entry {
        mat4 prev_mtx;
        uint64_t frame = 0;
        uint32_t generation = UINT32_MAX;
        uint32_t mesh_index = UINT32_MAX;
        uint32_t slot_base = 0;
        Guid model;
        uint64_t model_version = UINT64_MAX;
        std::vector<mat4> prev_skin;
        std::vector<mat4> prev_view_skin;
        std::vector<float> prev_morphs;
        std::vector<vec4> prev_hair;
        vec3 prev_box_min = vec3(0.0f);
        vec3 prev_box_max = vec3(0.0f);
        uint64_t skin_revision = UINT64_MAX;
        SkinAllocation skin;
    };
    std::vector<Entry> entries;
};

}
