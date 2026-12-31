#pragma once
#include <core/assets/mesh.h>
#include <core/assets/skeleton.h>
#include <vector>

namespace hh {

void rig_joint_map(const Skeleton& p_skeleton, const MeshRig& p_rig, std::vector<int32_t>& r_map);
void rig_skin(const std::vector<mat4>& p_skeleton_global, const MeshRig& p_rig, const std::vector<int32_t>& p_map, std::vector<mat4>& r_skin);

}
