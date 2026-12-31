#include <core/animation/pose_system.h>
#include <core/debug/cpu_profiler.h>
#include <core/animation/skinning.h>
#include <core/base/hash.h>
#include <core/threading/jobs.h>
#include <core/assets/asset_store.h>
#include <core/scene/components.h>
#include <core/scene/scene.h>

namespace hh {

void PoseSystem::clear()
{
    bindings.clear();
    mesh_version = UINT64_MAX;
    skeleton_version = UINT64_MAX;
}

const PoseSystem::Binding* PoseSystem::_binding(Guid p_mesh, const MeshRig& p_rig, const SkeletonAsset& p_skeleton)
{
    auto [it, added] = bindings.try_emplace(hash_combine(p_mesh.value, p_rig.skeleton.value));
    if (added) {
        rig_joint_map(p_skeleton.skeleton, p_rig, it->second.map);
        rig_skin(p_skeleton.rest_global, p_rig, it->second.map, it->second.rest_skin);
    }
    return &it->second;
}

void PoseSystem::update(Scene& r_world, const AssetStore& p_assets)
{
    if (mesh_version != p_assets.mesh_version || skeleton_version != p_assets.skeleton_version) {
        bindings.clear();
        mesh_version = p_assets.mesh_version;
        skeleton_version = p_assets.skeleton_version;
    }

    CpuProfiler& cpu = cpu_profiler();
    cpu.zone_begin("Gather Poses");
    std::vector<Entity> posed;
    r_world.view<MeshInstanceComponent>(Exclude<PoseComponent, DisabledTag>{}, [&](Entity p_entity, const MeshInstanceComponent& p_model) {
        if (p_model.is_static) return;
        if (p_assets.model_rig(p_model.mesh)) posed.push_back(p_entity);
    });
    for (Entity e : posed) r_world.add<PoseComponent>(e);

    _work.clear();
    r_world.view<MeshInstanceComponent, PoseComponent>(Exclude<DisabledTag>{}, [&](Entity, const MeshInstanceComponent& p_model, PoseComponent& r_pose) {
        if (p_model.is_static) return;
        Work& w = _work.emplace_back();
        w.pose = &r_pose;
        w.rig = p_assets.model_rig(p_model.mesh);
        const SkeletonAsset* entry = w.rig ? p_assets.skeleton(w.rig->skeleton) : nullptr;
        w.binding = entry ? _binding(p_assets.model_mesh_guid(p_model.mesh), *w.rig, *entry) : nullptr;
        w.skeleton = entry ? &entry->skeleton : nullptr;
        w.skeleton_guid = w.rig ? w.rig->skeleton : Guid{};
    });

    cpu.zone_end();

    const CpuScope scope("Skin Poses");
    job_system().parallel_for((uint32_t)_work.size(), 4, [this](uint32_t p_index) { _skin(_work[p_index]); }, JobPriority::HIGH, "Poses");
}

void PoseSystem::_skin(const Work& p_work)
{
    static thread_local std::vector<mat4> t_global;
    PoseComponent& r_pose = *p_work.pose;
    const Binding* binding = p_work.binding;
    r_pose.skin_revision++;
    if (!binding) {
        r_pose.skin.clear();
        return;
    }
    const MeshRig* rig = p_work.rig;
    const Skeleton* skeleton = p_work.skeleton;
    if (!skeleton || r_pose.skeleton != p_work.skeleton_guid || r_pose.local.size() != skeleton->joint_count()) {
        r_pose.skin = binding->rest_skin;
        return;
    }
    t_global.resize(r_pose.local.size());
    skeleton->globals(r_pose.local.data(), t_global.data());
    rig_skin(t_global, *rig, binding->map, r_pose.skin);
}

}
