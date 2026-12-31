#pragma once
#include <core/assets/asset_common.h>
#include <core/assets/guid.h>
#include <core/assets/material_asset.h>
#include <core/assets/mesh.h>
#include <core/assets/skeleton.h>
#include <core/base/error.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace hh {

struct AssetGpu
{
    virtual ~AssetGpu() = default;
    virtual void texture_load(Guid p_guid, const std::filesystem::path& p_bin) = 0;
    virtual void texture_unload(Guid p_guid) = 0;
    virtual bool mesh_load(Guid p_guid, const std::filesystem::path& p_bin) = 0;
    virtual void mesh_unload(Guid p_guid) = 0;
    virtual void model_set(Guid p_guid, Guid p_mesh, const std::vector<Guid>& p_materials) = 0;
    virtual void model_unload(Guid p_guid) = 0;
    virtual void material_set(const MaterialAsset& p_material) = 0;
    virtual void material_unload(Guid p_guid) = 0;
    virtual void particle_load(Guid p_guid, const std::filesystem::path& p_bin) = 0;
    virtual void particle_unload(Guid p_guid) = 0;
    virtual void terrain_load(Guid p_guid, const std::filesystem::path& p_bin) = 0;
    virtual void clear() = 0;
};

struct AssetStore
{
    struct Model {
        Guid mesh;
        std::vector<Guid> materials;
        std::vector<std::string> slot_names;
    };

    AssetGpu* gpu = nullptr;
    bool authoring = false;

    std::unordered_map<Guid, MeshInfo> meshes;
    std::unordered_map<Guid, Model> models;
    std::unordered_map<Guid, SkeletonAsset> skeletons;
    std::unordered_map<Guid, MaterialAsset> materials;
    uint64_t mesh_version = 0;
    uint64_t model_version = 0;
    uint64_t skeleton_version = 0;

    /*****************/
    /**** PROJECT ****/
    /*****************/

    void load(const std::filesystem::path& p_content_dir, const std::filesystem::path& p_assets_dir);
    void clear();

    /*****************/
    /**** LOADING ****/
    /*****************/

    void load_source(const std::filesystem::path& p_asset);
    void load_content(const std::filesystem::path& p_bin);
    void reload_content(const std::filesystem::path& p_bin);
    void unload(AssetType p_type, Guid p_guid);

    bool mesh_load(Guid p_guid, const std::filesystem::path& p_bin);
    void mesh_unload(Guid p_guid);
    void model_set(Guid p_guid, Guid p_mesh, const std::vector<Guid>& p_materials);
    void model_unload(Guid p_guid);
    Error material_set(const MaterialAsset& p_material);
    void material_unload(Guid p_guid);
    void texture_load(Guid p_guid, const std::filesystem::path& p_bin) { if (gpu) gpu->texture_load(p_guid, p_bin); }

    /*****************/
    /**** LOOKUPS ****/
    /*****************/

    template <typename T>
    static const T* _find(const std::unordered_map<Guid, T>& p_map, Guid p_guid) {
        const auto it = p_map.find(p_guid);
        return it == p_map.end() ? nullptr : &it->second;
    }

    const MeshInfo* mesh(Guid p_guid) const { return _find(meshes, p_guid); }
    const Model* model(Guid p_guid) const { return _find(models, p_guid); }
    const SkeletonAsset* skeleton(Guid p_guid) const { return _find(skeletons, p_guid); }
    const MaterialAsset* material(Guid p_guid) const { return _find(materials, p_guid); }
    Guid model_mesh_guid(Guid p_model) const;
    const MeshInfo* model_mesh(Guid p_model) const { return mesh(model_mesh_guid(p_model)); }
    const MeshRig* model_rig(Guid p_model) const;
};

}
