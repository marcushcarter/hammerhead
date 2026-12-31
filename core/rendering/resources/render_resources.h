#pragma once
#include <core/assets/asset_store.h>
#include <core/base/error.h>
#include <core/rendering/resources/geometry_pool.h>
#include <core/rendering/resources/material_cache.h>
#include <core/rendering/resources/mesh_slot_cache.h>
#include <core/rendering/resources/particle_program_cache.h>
#include <core/rendering/resources/studio_light.h>
#include <core/rendering/resources/terrain_cache.h>
#include <core/rendering/resources/texture_cache.h>
#include <core/rendering/resources/wind_noise.h>
#include <filesystem>

namespace hh {

struct RenderResources : AssetGpu
{
    TextureCache textures;
    GeometryPool geometry;
    MeshSlotCache mesh_slots;
    MaterialCache materials;
    TerrainCache terrain;
    ParticleProgramCache particle_programs;
    StudioLight studio;
    WindNoise wind_noise;
    drivers::DeviceDriverVulkan::Sampler material_sampler;
    drivers::DeviceDriverVulkan::Sampler linear_sampler;
    drivers::DeviceDriverVulkan::Sampler nearest_sampler;

    Error initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count);
    void shutdown(drivers::DeviceDriverVulkan& r_dd);

    void texture_load(Guid p_guid, const std::filesystem::path& p_bin) override { textures.load(p_guid, p_bin); }
    void texture_unload(Guid p_guid) override { textures.unload(p_guid); }
    bool mesh_load(Guid p_guid, const std::filesystem::path& p_bin) override { return geometry.load(p_guid, p_bin) != GeometryPool::INVALID_MESH; }
    void mesh_unload(Guid p_guid) override { geometry.unload(p_guid); }
    void model_set(Guid p_guid, Guid p_mesh, const std::vector<Guid>& p_materials) override { mesh_slots.set(p_guid, p_mesh, p_materials); }
    void model_unload(Guid p_guid) override { mesh_slots.unload(p_guid); }
    void material_set(const MaterialAsset& p_material) override { materials.set(p_material); }
    void material_unload(Guid p_guid) override { materials.unload(p_guid); }
    void particle_load(Guid p_guid, const std::filesystem::path& p_bin) override { particle_programs.load(p_guid, p_bin); }
    void particle_unload(Guid p_guid) override { particle_programs.unload(p_guid); }
    void terrain_load(Guid p_guid, const std::filesystem::path& p_bin) override { terrain.register_path(p_guid, p_bin); }
    void clear() override;
};

}
