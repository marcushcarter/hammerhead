#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

static constexpr uint32_t TEXTURE_NONE = 0xFFFFFFFFu;
static constexpr uint32_t MATERIAL_DEFAULT = 0u;
static constexpr uint32_t MATERIAL_MODEL_MASK = 0xFu;
static constexpr uint32_t MATERIAL_ALPHA_SHIFT = 4u;
static constexpr uint32_t MATERIAL_FLAG_TWO_SIDED = 1u << 6;
static constexpr uint32_t MATERIAL_MASK_CHANNEL_SHIFT = 7u;
static constexpr uint32_t MATERIAL_ROUGHNESS_CHANNEL_SHIFT = 9u;
static constexpr uint32_t MATERIAL_METALLIC_CHANNEL_SHIFT = 11u;
static constexpr uint32_t MATERIAL_AO_CHANNEL_SHIFT = 13u;
static constexpr uint32_t MATERIAL_FLAG_UV = 1u << 15;
static constexpr uint32_t MATERIAL_FLAG_EMISSIVE = 1u << 16;
static constexpr uint32_t MATERIAL_FLAG_NO_SHADOW = 1u << 17;
static constexpr uint32_t MATERIAL_FLAG_HAIR_STRIPS = 1u << 18;

static constexpr uint32_t RASTER_BIN_OPAQUE = 0u;
static constexpr uint32_t RASTER_BIN_TWO_SIDED = 1u;
static constexpr uint32_t RASTER_BIN_MASKED = 2u;
static constexpr uint32_t RASTER_BIN_TRANSLUCENT = 4u;
static constexpr uint32_t RASTER_BIN_COUNT = 4u;
static constexpr uint32_t SLOT_BIN_SHIFT = 29u;
static constexpr uint32_t SLOT_MATERIAL_MASK = (1u << SLOT_BIN_SHIFT) - 1u;

static constexpr uint32_t SHADING_TILE_SIZE = 8u;
static constexpr uint32_t SHADING_TILE_SKY = 0u;
static constexpr uint32_t SHADING_TILE_LIT = 1u;
static constexpr uint32_t SHADING_TILE_SKIN = 2u;
static constexpr uint32_t SHADING_TILE_HAIR = 3u;
static constexpr uint32_t SHADING_TILE_EYE = 4u;
static constexpr uint32_t SHADING_TILE_TYPES = 5u;
static constexpr uint32_t SHADING_TILE_SUBSURFACE = 5u;
static constexpr uint32_t SHADING_TILE_LISTS = 6u;
static constexpr uint32_t SHADING_TILES_HEADER_SIZE = SHADING_TILE_LISTS * 16u + 16u;
static constexpr uint32_t SHADING_TILES_ARGS_STRIDE = 16u;

inline uint32_t shading_tile_count(uint32_t p_width, uint32_t p_height)
{
    return ((p_width + SHADING_TILE_SIZE - 1) / SHADING_TILE_SIZE) * ((p_height + SHADING_TILE_SIZE - 1) / SHADING_TILE_SIZE);
}

inline uint32_t shading_mask_count(uint32_t p_width, uint32_t p_height)
{
    const uint32_t x = (p_width + SHADING_TILE_SIZE - 1) / SHADING_TILE_SIZE;
    const uint32_t y = (p_height + SHADING_TILE_SIZE - 1) / SHADING_TILE_SIZE;
    return y * ((x + 31) / 32) + x * ((y + 31) / 32);
}

struct GPUMaterial
{
    uint32_t flags;
    uint32_t mask_tex;
    float alpha_cutoff;
    uint32_t color;
    uint32_t base_tex;
    uint32_t model_color;
    uint32_t model_data;
    uint32_t model_params;
    uint32_t normal_tex;
    uint32_t roughness_tex;
    uint32_t metallic_tex;
    uint32_t ao_tex;
    uint32_t surface;
    uint32_t model_extra;
    uint32_t skin_tex;
    uint32_t skin_params;
};
static_assert(sizeof(GPUMaterial) == 64, "GPUMaterial layout changed");

static constexpr float HAIR_SPECULAR_MAX = 2.0f;
static constexpr float IRIS_SIZE_MAX = 1.275f;
static constexpr float SCATTER_RADIUS_MAX_MM = 20.0f;
static constexpr float PORE_TILES_MAX = 255.0f;

inline uint32_t material_unorm8(float p_v)
{
    return (uint32_t)(glm::clamp(p_v, 0.0f, 1.0f) * 255.0f + 0.5f);
}

inline uint32_t material_surface(float p_roughness, float p_metallic, float p_ao_scale, float p_normal_scale)
{
    return material_unorm8(p_roughness) | (material_unorm8(p_metallic) << 8) | (material_unorm8(p_ao_scale) << 16) | (material_unorm8(p_normal_scale) << 24);
}

}
