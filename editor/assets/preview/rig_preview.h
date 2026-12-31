#pragma once
#include <core/assets/mesh.h>
#include <core/scene/scene.h>
#include <imgui.h>
#include <filesystem>
#include <string>
#include <vector>

namespace hh {

struct Camera;
struct DebugDraw;
struct EditorContext;
struct GeometryPool;

struct RigPreview
{
    static constexpr double POLL_S = 1.0;

    MeshRig rig;
    std::vector<std::string> morph_names;
    std::vector<float> morph_weights;
    float blush = 0.0f;
    vec3 wrinkles = vec3(0.0f);
    bool skinned = false;
    Guid skeleton;
    uint32_t missing_joints = 0;
    uint64_t version = 0;

    Skeleton _skeleton;
    std::vector<mat4> _global;
    std::vector<int32_t> _map;
    std::vector<mat4> _skin;
    Guid _mesh;
    Guid _skeleton_loaded;
    std::filesystem::file_time_type _mesh_time{};
    double _poll = -1.0e9;
    bool _stale = true;

    void refresh(EditorContext& ctx, Guid p_mesh);
    void show(Guid p_mesh, const MeshRig& p_rig, const Skeleton& p_skeleton, const std::vector<std::string>& p_morphs);
    void invalidate() { _mesh = Guid{}; }
    const Skeleton& skeleton_data() const { return _skeleton; }
    void pose(const JointTransform* p_local);
    void pose_morphs(const std::vector<float>& p_weights);
    void apply(Scene& r_world, Entity p_entity) const;
    void draw_bones(DebugDraw& r_draw, const float* p_weights = nullptr) const;
    bool bounds(const GeometryPool& p_geometry, Guid p_mesh, vec3& r_center, float& r_radius) const;
    void _load_skeleton(EditorContext& ctx);

    static Guid find_mesh(EditorContext& ctx, Guid p_skeleton);
};

}
