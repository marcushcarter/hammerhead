#pragma once
#include <core/base/bvh.h>
#include <core/rendering/gpu/instance.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace hh {

using namespace glm;

struct StaticInstanceCache
{
    std::vector<Instance> instances;
    std::vector<Transform> transforms;
    std::vector<uint32_t> meshlet_counts;
    std::vector<vec3> bounds_min;
    std::vector<vec3> bounds_max;
    Bvh bvh;
    uint32_t meshlet_ref_capacity = 0;

    uint64_t version = 0;
    uint64_t world_version = UINT64_MAX;
    uint64_t geometry_version = UINT64_MAX;
    uint64_t model_version = UINT64_MAX;
    std::vector<uint64_t> uploaded_version;

    uint32_t count() const { return (uint32_t)instances.size(); }

    void clear() {
        instances.clear();
        transforms.clear();
        meshlet_counts.clear();
        bounds_min.clear();
        bounds_max.clear();
        bvh.clear();
        meshlet_ref_capacity = 0;
        world_version = UINT64_MAX;
        geometry_version = UINT64_MAX;
        model_version = UINT64_MAX;
        version++;
    }
};

}
