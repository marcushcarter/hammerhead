#ifndef SHADING_TILES_GLSL
#define SHADING_TILES_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "common/gbuffer.glsl"

const uint SHADING_TILE_SIZE = 8u;

const uint SHADING_TILE_SKY = 0u;
const uint SHADING_TILE_LIT = 1u;
const uint SHADING_TILE_SKIN = 2u;
const uint SHADING_TILE_HAIR = 3u;
const uint SHADING_TILE_EYE = 4u;
const uint SHADING_TILE_TYPES = 5u;
const uint SHADING_TILE_SUBSURFACE = 5u;
const uint SHADING_TILE_LISTS = 6u;

const uint SHADING_PATHS_SUBSURFACE = (1u << SHADING_TILE_SKIN) | (1u << SHADING_TILE_EYE);

const uint SHADING_TILE_DISPATCH_MAX = 65535u;

layout(buffer_reference, scalar) buffer ShadingTileBuffer {
    uvec4 args[SHADING_TILE_LISTS];
    uint done;
    uint capacity;
    uint _pad0;
    uint _pad1;
    uint tiles[];
};

uint shading_model_tile(uint p_model) {
    if (p_model == GB_MODEL_SKIN) return SHADING_TILE_SKIN;
    if (p_model == GB_MODEL_HAIR) return SHADING_TILE_HAIR;
    if (p_model == GB_MODEL_EYE) return SHADING_TILE_EYE;
    return SHADING_TILE_LIT;
}

uint shading_mask_words(uint p_tiles) { return (p_tiles + 31u) >> 5u; }
uint shading_mask_row(uvec2 p_grid, uvec2 p_tile) { return SHADING_TILE_LISTS * p_grid.x * p_grid.y + p_tile.y * shading_mask_words(p_grid.x) + (p_tile.x >> 5u); }
uint shading_mask_column(uvec2 p_grid, uvec2 p_tile) { return SHADING_TILE_LISTS * p_grid.x * p_grid.y + p_grid.y * shading_mask_words(p_grid.x) + p_tile.x * shading_mask_words(p_grid.y) + (p_tile.y >> 5u); }

uint shading_tile_pack(uvec2 p_tile) { return p_tile.x | (p_tile.y << 16u); }
uvec2 shading_tile_unpack(uint p_packed) { return uvec2(p_packed & 0xFFFFu, p_packed >> 16u); }

#endif
