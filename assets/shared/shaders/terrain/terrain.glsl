#ifndef TERRAIN_GLSL
#define TERRAIN_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_buffer_reference_uvec2 : require

const int TERRAIN_TILE_QUADS = 256;
const int TERRAIN_GRID_TILES = 128;
const int TERRAIN_GRID_HALF = 64;
const uint TERRAIN_GRID_CELLS = 16384u;
const uint TERRAIN_APRON = 1u;
const uint TERRAIN_COARSE_LEVEL = 4u;
const uint TERRAIN_COARSE_WORDS = 181u;
const uint TERRAIN_LEVELS = 9u;
const uint TERRAIN_ROOT_LEVEL = 8u;
const uint TERRAIN_LOD_NONE = 0xFFFFFFFFu;
const uint TERRAIN_NO_TILE = 0xFFFFFFFFu;
const uint TERRAIN_QUARTER_QUADS = 8u;

const vec3 TERRAIN_FLAT_ALBEDO = vec3(0.09, 0.15, 0.045);
const vec3 TERRAIN_STEEP_ALBEDO = vec3(0.2, 0.19, 0.18);
const float TERRAIN_CHECKER_SIZES[3] = float[3](1.0, 16.0, 256.0);
const float TERRAIN_CHECKER_DARKEN[3] = float[3](0.25, 0.3, 0.3);
const float TERRAIN_STEEP_START = 0.87;
const float TERRAIN_STEEP_END = 0.71;

struct TerrainPatch {
    int origin_x;
    int origin_z;
    uint tile;
    uint packed;
    float height_lo;
    float height_hi;
};

struct TerrainTile {
    uint word_base;
    uint lod;
    float base;
    uint cell;
};

layout(buffer_reference, scalar) buffer TerrainHeightBuffer { uint data[]; };
layout(buffer_reference, scalar) buffer TerrainTileBuffer { TerrainTile data[]; };
layout(buffer_reference, scalar) buffer TerrainPatchBuffer { TerrainPatch data[]; };
layout(buffer_reference, scalar) readonly buffer TerrainBoundsBuffer { uint data[]; };

layout(buffer_reference, scalar) buffer TerrainBuffer {
    vec4 morph_camera;
    vec4 morph[TERRAIN_LEVELS];
    float ground;
    float height_scale;
    float height_lo;
    float height_hi;
    uint tile_count;
    uint grads_base;
    TerrainHeightBuffer heights;
    TerrainTileBuffer tile_table;
    TerrainPatchBuffer patches;
    TerrainBoundsBuffer bounds;
};

ivec2 terrain_cell(vec2 p_xz) {
    return ivec2(floor(p_xz / float(TERRAIN_TILE_QUADS)));
}

uint terrain_cell_tile(TerrainBuffer p_t, ivec2 p_cell) {
    const ivec2 c = p_cell + TERRAIN_GRID_HALF;
    if (any(lessThan(c, ivec2(0))) || any(greaterThanEqual(c, ivec2(TERRAIN_GRID_TILES)))) return TERRAIN_NO_TILE;
    return p_t.bounds.data[c.y * TERRAIN_GRID_TILES + c.x];
}

uint terrain_tile_at(TerrainBuffer p_t, vec2 p_xz) {
    return terrain_cell_tile(p_t, terrain_cell(p_xz));
}

ivec2 terrain_tile_cell(TerrainTile p_entry) {
    return ivec2(p_entry.cell % uint(TERRAIN_GRID_TILES), p_entry.cell / uint(TERRAIN_GRID_TILES)) - TERRAIN_GRID_HALF;
}

uint terrain_tile_level(TerrainTile p_entry) {
    return p_entry.lod == TERRAIN_LOD_NONE ? TERRAIN_COARSE_LEVEL : p_entry.lod;
}

uint terrain_word_base(TerrainTile p_entry, uint p_tile, uint p_level) {
    return p_level >= TERRAIN_COARSE_LEVEL ? p_tile * TERRAIN_COARSE_WORDS : p_entry.word_base;
}

uint terrain_row(uint p_level) {
    return (uint(TERRAIN_TILE_QUADS) >> p_level) + 1u + 2u * TERRAIN_APRON;
}

float terrain_u16(TerrainHeightBuffer p_heights, uint p_word_base, uint p_index) {
    const uint w = p_heights.data[p_word_base + (p_index >> 1u)];
    return float((w >> ((p_index & 1u) * 16u)) & 0xFFFFu);
}

float terrain_fetch(TerrainBuffer p_t, TerrainTile p_entry, uint p_tile, uint p_level, uvec2 p_i) {
    const uint r = p_level >= TERRAIN_COARSE_LEVEL ? TERRAIN_COARSE_LEVEL : p_entry.lod;
    const uvec2 s = p_i * (1u << (p_level - r)) + TERRAIN_APRON;
    return terrain_u16(p_t.heights, terrain_word_base(p_entry, p_tile, p_level), s.y * terrain_row(r) + s.x);
}

float terrain_level_height(TerrainBuffer p_t, uint p_tile, uint p_level, vec2 p_xz) {
    if (p_tile == TERRAIN_NO_TILE) return p_t.ground;
    const TerrainTile e = p_t.tile_table.data[p_tile];
    const float n = float(uint(TERRAIN_TILE_QUADS) >> p_level);
    const vec2 local = clamp((p_xz - vec2(terrain_tile_cell(e) * TERRAIN_TILE_QUADS)) / float(1u << p_level), vec2(0.0), vec2(n));
    const vec2 c0 = min(floor(local), vec2(n - 1.0));
    const vec2 f = local - c0;
    const uvec2 i = uvec2(c0);
    float h = terrain_fetch(p_t, e, p_tile, p_level, i);
    if (f.x > 0.0 || f.y > 0.0) {
        const float h10 = terrain_fetch(p_t, e, p_tile, p_level, i + uvec2(1u, 0u));
        const float h01 = terrain_fetch(p_t, e, p_tile, p_level, i + uvec2(0u, 1u));
        const float h11 = terrain_fetch(p_t, e, p_tile, p_level, i + uvec2(1u, 1u));
        h = mix(mix(h, h10, f.x), mix(h01, h11, f.x), f.y);
    }
    return e.base + h * p_t.height_scale;
}

float terrain_height(TerrainBuffer p_t, vec2 p_xz) {
    const uint tile = terrain_tile_at(p_t, p_xz);
    if (tile == TERRAIN_NO_TILE) return p_t.ground;
    return terrain_level_height(p_t, tile, terrain_tile_level(p_t.tile_table.data[tile]), p_xz);
}

vec2 terrain_grad(TerrainBuffer p_t, uint p_base, uint p_index) {
    const int w = int(p_t.heights.data[p_t.grads_base + p_base * 2u + p_index]);
    return vec2(float(bitfieldExtract(w, 0, 16)), float(bitfieldExtract(w, 16, 16)));
}

vec3 terrain_normal(TerrainBuffer p_t, vec2 p_xz) {
    const uint tile = terrain_tile_at(p_t, p_xz);
    if (tile == TERRAIN_NO_TILE) return vec3(0.0, 1.0, 0.0);
    const TerrainTile e = p_t.tile_table.data[tile];
    const uint level = terrain_tile_level(e);
    const float step = float(1u << level);
    const float n = float(uint(TERRAIN_TILE_QUADS) >> level);
    const vec2 local = clamp((p_xz - vec2(terrain_tile_cell(e) * TERRAIN_TILE_QUADS)) / step, vec2(0.0), vec2(n));
    const vec2 c0 = min(floor(local), vec2(n - 1.0));
    const vec2 f = local - c0;
    const uvec2 s = uvec2(c0) + TERRAIN_APRON;
    const uint row = terrain_row(level);
    const uint base = terrain_word_base(e, tile, level);
    const uint i00 = s.y * row + s.x;
    const uint i01 = i00 + row;
    const vec2 g = mix(mix(terrain_grad(p_t, base, i00), terrain_grad(p_t, base, i00 + 1u), f.x), mix(terrain_grad(p_t, base, i01), terrain_grad(p_t, base, i01 + 1u), f.x), f.y);
    return normalize(vec3(g.x * p_t.height_scale, step, g.y * p_t.height_scale));
}

vec3 terrain_albedo(vec3 p_normal) {
    return mix(TERRAIN_STEEP_ALBEDO, TERRAIN_FLAT_ALBEDO, smoothstep(TERRAIN_STEEP_END, TERRAIN_STEEP_START, p_normal.y));
}

float terrain_checker(vec2 p_xz, vec2 p_footprint) {
    float shade = 1.0;
    for (int i = 0; i < 3; i++) {
        const vec2 p = p_xz / TERRAIN_CHECKER_SIZES[i];
        const vec2 w = max(p_footprint / TERRAIN_CHECKER_SIZES[i], vec2(0.01));
        const vec2 s = 2.0 * (abs(fract((p - 0.5 * w) * 0.5) - 0.5) - abs(fract((p + 0.5 * w) * 0.5) - 0.5)) / w;
        shade *= 1.0 - TERRAIN_CHECKER_DARKEN[i] * (0.5 - 0.5 * s.x * s.y);
    }
    return shade;
}

#endif
