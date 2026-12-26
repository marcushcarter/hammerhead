#pragma once
#include <core/rendering/resources/geometry_pool.h>
#include <core/rendering/resources/material_cache.h>
#include <core/rendering/resources/mesh_slot_cache.h>
#include <core/rendering/resources/particle_program_cache.h>
#include <core/rendering/resources/skeleton_cache.h>
#include <core/rendering/resources/studio_light.h>
#include <core/rendering/resources/terrain_cache.h>
#include <core/rendering/resources/texture_cache.h>
#include <core/rendering/resources/wind_noise.h>

namespace hh {

struct RenderResources
{
    TextureCache textures;
    GeometryPool geometry;
    MeshSlotCache mesh_slots;
    MaterialCache materials;
    SkeletonCache skeletons;
    TerrainCache terrain;
    ParticleProgramCache particle_programs;
    StudioLight studio;
    WindNoise wind_noise;
    drivers::DeviceDriverVulkan::Sampler material_sampler;
    drivers::DeviceDriverVulkan::Sampler linear_sampler;
    drivers::DeviceDriverVulkan::Sampler nearest_sampler;
};

}
