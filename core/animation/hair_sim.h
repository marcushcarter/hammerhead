#pragma once
#include <core/assets/mesh.h>
#include <core/base/error.h>
#include <core/scene/components.h>
#include <vector>

namespace hh {

struct HairSim
{
    static constexpr uvec3 DIMS = uvec3(15, 20, 14);
    static constexpr uint32_t COUNT = DIMS.x * DIMS.y * DIMS.z;
    static constexpr uint32_t SOURCE_LOD = 1;
    static constexpr size_t MAX_BODY_VERTICES = 16000;
    static constexpr size_t MAX_HAIR_VERTICES = 8000;
    static constexpr uint32_t BATCH = 300;

    static constexpr float GRID_MARGIN = 0.01f;
    static constexpr float BODY_RANGE = 0.09f;
    static constexpr float CLEARANCE = 0.012f;
    static constexpr float HAIR_CLEARANCE = 0.008f;
    static constexpr float MAX_PUSH = 0.05f;
    static constexpr float GAP_MIN = -0.06f;
    static constexpr float GAP_MAX = 0.14f;
    static constexpr float GAP_STEPS = 4095.0f;
    static constexpr float TORSO_FOLLOW = 0.85f;
    static constexpr float MAX_SWING = 0.08f;
    static constexpr float MAX_OFFSET = 0.1f;
    static constexpr float TELEPORT = 0.25f;
    static constexpr float MAX_STEP = 0.5f;
    static constexpr float STEP_RATE = 120.0f;
    static constexpr int MAX_SUBSTEPS = 12;
    static constexpr float ROOT_FREQUENCY = 4.5f;
    static constexpr float TIP_FREQUENCY = 0.8f;
    static constexpr float DAMPING = 0.25f;
    static constexpr float NEIGHBOUR_PULL = 45.0f;
    static constexpr float VERTICAL_PULL = 1.5f;
    static constexpr float DRAG = 20.0f;

    struct Bones {
        int32_t head = -1;
        int32_t torso = -1;
        float head_height = 0.0f;
        float neck_height = 0.0f;
    };

    struct BodyPoint {
        vec3 position;
        vec3 normal;
        SkinVertex skin;
    };

    HairOffsets offsets;
    bool ready = false;

    Bones _bones;
    float _scale = 1.0f;
    float _drape = 0.0f;
    bool _settled = false;
    std::vector<BodyPoint> _body;
    std::vector<uint8_t> _near;
    std::vector<float> _rest_gap;
    std::vector<SkinVertex> _skin;
    std::vector<vec3> _rest;
    std::vector<float> _loose;
    std::vector<float> _resting;
    std::vector<float> _frequency;
    std::vector<vec3> _position;
    std::vector<vec3> _velocity;
    std::vector<vec3> _posed;
    std::vector<vec3> _target;
    std::vector<vec3> _target_last;
    std::vector<vec3> _offset;
    std::vector<vec3> _acceleration;
    std::vector<vec3> _body_position;
    std::vector<vec3> _body_normal;

    static Error bake(const MeshData& p_mesh, int32_t p_head_joint, float p_scale, MeshHairGrid& r_grid);
    Error load(const MeshHairGrid& p_grid, const Bones& p_bones, const vec3& p_eyes, float p_scale);
    void reset() { _settled = false; }
    void step(const std::vector<mat4>& p_skin, float p_dt, float p_swing);

    void _place(const std::vector<mat4>& p_skin);
    void _substep(float p_blend, float p_dt);
};

}
