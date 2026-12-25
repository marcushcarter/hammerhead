#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

static constexpr uint32_t SDF_CLIPMAP_LEVELS = 5;
static constexpr float SDF_CLIPMAP_VOXELS[SDF_CLIPMAP_LEVELS] = { 0.25f, 1.0f, 4.0f, 16.0f, 32.0f };
static constexpr float SDF_CLIPMAP_THICKEN_VOXELS[SDF_CLIPMAP_LEVELS] = { 0.0f, 0.6f, 0.5f, 0.5f, 0.5f };
static constexpr uint32_t SDF_CLIPMAP_RESOLUTION = 128;
static constexpr float SDF_CLIPMAP_BAND_VOXELS = 8.0f;
static constexpr uint32_t SDF_UPDATE_TILE = 8;

struct SdfInstance
{
    vec4 world_to_local[3];
    vec3 box_min;
    float scale;
    vec3 box_max;
    uint32_t sdf;
    uint32_t slot_base;
    uint32_t tint;
    uint32_t slot_count;
    uint32_t _pad;
};
static_assert(sizeof(SdfInstance) == 96, "SdfInstance must match the GPU SdfInstance");

struct SdfLevelGpu
{
    vec3 min;
    float voxel;
    vec3 max;
    float band;
    uint32_t distance_index;
    uint32_t material_index;
    uint32_t _pad[2];
};
static_assert(sizeof(SdfLevelGpu) == 48, "SdfLevelGpu must match the GPU SdfLevel");

struct SdfClipmapGpu
{
    uint32_t level_count;
    uint32_t valid_mask;
    uint32_t sampler_index;
    uint32_t resolution;
    SdfLevelGpu levels[SDF_CLIPMAP_LEVELS];
};
static_assert(sizeof(SdfClipmapGpu) == 16 + 48 * SDF_CLIPMAP_LEVELS, "SdfClipmapGpu must match the GPU SdfClipmap");

}
