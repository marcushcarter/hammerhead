#pragma once
#include <core/assets/skeleton.h>
#include <editor/assets/import/mesh_cooker.h>

struct aiScene;

namespace hh {

struct SkeletonCooker
{
    static bool build(const aiScene* p_scene, const MeshCooker::CookSettings& p_settings, Skeleton& r_skeleton);
};

}
