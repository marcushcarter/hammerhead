#include <core/assets/asset_store.h>

namespace hh {

/*****************/
/**** PROJECT ****/
/*****************/

void AssetStore::load(const std::filesystem::path& p_content_dir, const std::filesystem::path& p_assets_dir)
{
    authoring = !p_assets_dir.empty();
    std::error_code ec;
    if (authoring && std::filesystem::exists(p_assets_dir, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(p_assets_dir, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (it->is_regular_file(ec)) load_source(it->path());
        }
    }
    ec.clear();
    if (!std::filesystem::exists(p_content_dir, ec)) return;
    for (auto it = std::filesystem::recursive_directory_iterator(p_content_dir, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file(ec) && it->path().extension() == ".bin") load_content(it->path());
    }
}

void AssetStore::clear()
{
    if (gpu) gpu->clear();
    meshes.clear();
    models.clear();
    skeletons.clear();
    materials.clear();
    mesh_version++;
    model_version++;
    skeleton_version++;
}

/*****************/
/**** LOADING ****/
/*****************/

void AssetStore::load_source(const std::filesystem::path& p_asset)
{
    const std::filesystem::path extension = p_asset.extension();
    if (extension == ".material") {
        MaterialAsset material;
        if (material.load(p_asset) == Error::OK) material_set(material);
    } else if (extension == ".mesh") {
        Guid guid;
        std::vector<Guid> slots;
        std::vector<std::string> slot_names;
        if (!mesh_asset_materials(p_asset, guid, slots, &slot_names)) return;
        model_set(guid, guid, slots);
        models[guid].slot_names = std::move(slot_names);
    }
}

void AssetStore::load_content(const std::filesystem::path& p_bin)
{
    AssetHeader header{};
    if (!read_asset_header(p_bin, header)) return;
    switch (header.type) {
        case AssetType::TEXTURE:
            texture_load(header.guid, p_bin);
            break;
        case AssetType::MESH: {
            mesh_load(header.guid, p_bin);
            if (authoring) break;
            std::vector<Guid> slots;
            mesh_read_materials(p_bin, slots);
            model_set(header.guid, header.guid, slots);
            break;
        }
        case AssetType::PARTICLE:
            if (gpu) gpu->particle_load(header.guid, p_bin);
            break;
        case AssetType::TERRAIN:
            if (gpu) gpu->terrain_load(header.guid, p_bin);
            break;
        case AssetType::MATERIAL: {
            if (authoring) break;
            MaterialAsset material;
            if (material.load_cooked(p_bin) == Error::OK) material_set(material);
            break;
        }
        default:
            break;
    }
}

void AssetStore::reload_content(const std::filesystem::path& p_bin)
{
    AssetHeader header{};
    if (!read_asset_header(p_bin, header)) return;
    if (header.type == AssetType::TEXTURE && gpu) gpu->texture_unload(header.guid);
    if (header.type == AssetType::MESH) mesh_unload(header.guid);
    load_content(p_bin);
}

void AssetStore::unload(AssetType p_type, Guid p_guid)
{
    switch (p_type) {
        case AssetType::TEXTURE:
            if (gpu) gpu->texture_unload(p_guid);
            break;
        case AssetType::MESH:
        case AssetType::HUMAN:
            mesh_unload(p_guid);
            model_unload(p_guid);
            break;
        case AssetType::MATERIAL:
            material_unload(p_guid);
            break;
        case AssetType::PARTICLE:
            if (gpu) gpu->particle_unload(p_guid);
            break;
        default:
            break;
    }
}

bool AssetStore::mesh_load(Guid p_guid, const std::filesystem::path& p_bin)
{
    if (meshes.contains(p_guid)) return true;
    if (gpu && !gpu->mesh_load(p_guid, p_bin)) return false;
    MeshInfo info;
    mesh_read_info(p_bin, info);
    meshes.insert_or_assign(p_guid, std::move(info));
    mesh_version++;

    SkeletonAsset skeleton;
    if (skeleton.skeleton.load_cooked(p_bin) != Error::OK || skeleton.skeleton.guid != p_guid) return true;
    skeleton.rest_global.resize(skeleton.skeleton.joint_count());
    skeleton.skeleton.globals(skeleton.skeleton.rest.data(), skeleton.rest_global.data());
    skeletons.insert_or_assign(p_guid, std::move(skeleton));
    skeleton_version++;
    return true;
}

void AssetStore::mesh_unload(Guid p_guid)
{
    if (gpu) gpu->mesh_unload(p_guid);
    if (meshes.erase(p_guid)) mesh_version++;
    if (skeletons.erase(p_guid)) skeleton_version++;
}

void AssetStore::model_set(Guid p_guid, Guid p_mesh, const std::vector<Guid>& p_materials)
{
    auto [it, added] = models.try_emplace(p_guid);
    Model& model = it->second;
    if (added || model.mesh != p_mesh) {
        model = Model{};
        model.mesh = p_mesh;
        model_version++;
    }
    model.materials = p_materials;
    if (gpu) gpu->model_set(p_guid, p_mesh, p_materials);
}

void AssetStore::model_unload(Guid p_guid)
{
    if (gpu) gpu->model_unload(p_guid);
    if (models.erase(p_guid)) model_version++;
}

Error AssetStore::material_set(const MaterialAsset& p_material)
{
    if (!p_material.guid.valid()) return Error::FAILED;
    materials.insert_or_assign(p_material.guid, p_material);
    if (gpu) gpu->material_set(p_material);
    return Error::OK;
}

void AssetStore::material_unload(Guid p_guid)
{
    if (gpu) gpu->material_unload(p_guid);
    materials.erase(p_guid);
}

/*****************/
/**** LOOKUPS ****/
/*****************/

Guid AssetStore::model_mesh_guid(Guid p_model) const
{
    const Model* found = model(p_model);
    return found && meshes.contains(found->mesh) ? found->mesh : Guid{};
}

const MeshRig* AssetStore::model_rig(Guid p_model) const
{
    const MeshInfo* info = model_mesh(p_model);
    return info && !info->rig.joints.empty() ? &info->rig : nullptr;
}

}
