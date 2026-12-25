#pragma once
#include <core/assets/guid.h>
#include <core/base/bvh.h>
#include <core/rendering/gpu/direct_light.h>
#include <core/rendering/gpu/instance.h>
#include <core/rendering/gpu/skin.h>
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

struct StaticInstances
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

    uint32_t count() { return (uint32_t)instances.size(); }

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

struct SunCascadeCache
{
    mat4 view_proj = mat4(1.0f);
    vec4 params = vec4(0.0f);
    vec4 planes[SUN_CASCADE_MAX_PLANES] = {};
    uint32_t plane_count = 0;
    vec4 sphere = vec4(0.0f);
    vec3 sun = vec3(0.0f);
    uint64_t frame = 0;
    uint32_t size = 0;
    bool valid = false;
};

struct ViewCache
{
    static constexpr uint32_t JOINT_FRAMES = 4;

    StaticInstances static_insts;

    struct EntityCache {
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
        vec3 prev_box_min = vec3(0.0f);
        vec3 prev_box_max = vec3(0.0f);
        uint64_t skin_revision = UINT64_MAX;
        uint32_t joint_base = UINT32_MAX;
        uint32_t joint_size = 0;
        uint64_t written_curr[JOINT_FRAMES] = { UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX };
        uint64_t written_prev[JOINT_FRAMES] = { UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX };
        uint32_t skin_vertex_base = UINT32_MAX;
        uint32_t skin_vertex_size = 0;
        uint32_t skin_slot = UINT32_MAX;
    };
    std::vector<EntityCache> entity_cache;

    SunCascadeCache sun_cache[SUN_CASCADE_COUNT];
    bool sun_cascade_history[SUN_CASCADE_COUNT] = {};
    uint64_t sun_frame = 0;

    std::vector<uvec2> joint_free;
    uint32_t joint_top = 0;
    bool joint_reset = false;

    std::vector<uvec2> skin_vertex_free;
    uint32_t skin_vertex_top = 0;
    std::vector<uint32_t> skin_slot_free;
    uint32_t skin_slot_top = 0;
    uint32_t skin_frame = 2;
    bool skin_states_clear = true;

    uint32_t joint_alloc(uint32_t p_count);
    void joint_release(EntityCache& r_cache);
    bool skin_vertex_alloc(EntityCache& r_cache, uint32_t p_count);
    void joint_clear();
};

}
