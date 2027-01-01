#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "common/camera.glsl"
#include "terrain/terrain.glsl"
#include "terrain/terrain_draw.glsl"

layout(push_constant, scalar) uniform Push {
    CameraBuffer camera;
    TerrainBuffer terrain;
    TerrainVisibleBuffer visible;
    uint phase;
} pc;

layout(location = 0) flat out uint v_patch;

const uint QUARTER_ROW = TERRAIN_QUARTER_QUADS + 1u;

bvec2 flat_edge(TerrainBuffer p_t, uint p_tile, vec2 p_p) {
    const ivec2 cell = terrain_tile_cell(p_t.tile_table.data[p_tile]);
    const ivec2 local = ivec2(p_p) - cell * TERRAIN_TILE_QUADS;
    bvec2 slide = bvec2(false);
    if (local.x == 0 || local.x == TERRAIN_TILE_QUADS) slide.y = terrain_cell_tile(p_t, cell + ivec2(local.x == 0 ? -1 : 1, 0)) == TERRAIN_NO_TILE;
    if (local.y == 0 || local.y == TERRAIN_TILE_QUADS) slide.x = terrain_cell_tile(p_t, cell + ivec2(0, local.y == 0 ? -1 : 1)) == TERRAIN_NO_TILE;
    return slide;
}

void main() {
    const uint patch_index = pc.visible.data[pc.phase * TERRAIN_MAX_PATCHES + uint(gl_InstanceIndex)];
    const TerrainPatch tp = pc.terrain.patches.data[patch_index];
    TerrainBuffer t = pc.terrain;
    const uint level = tp.packed & 15u;
    const uint quarter = (tp.packed >> 4u) & 3u;
    const uint vi = uint(gl_VertexIndex);
    const vec2 g = vec2(uvec2(quarter & 1u, quarter >> 1u) * TERRAIN_QUARTER_QUADS + uvec2(vi % QUARTER_ROW, vi / QUARTER_ROW));

    vec2 p = vec2(tp.origin_x, tp.origin_z) + g * float(1u << level);
    float h = terrain_level_height(t, tp.tile, level, p);
    for (uint l = level; l < TERRAIN_ROOT_LEVEL; l++) {
        const vec4 m = t.morph[l];
        const float k = clamp((distance(vec3(p.x, h, p.y), t.morph_camera.xyz) - m.x) * m.y, 0.0, 1.0);
        if (k <= 0.0) break;
        const float step = float(1u << l);
        vec2 odd = mod(p / step, 2.0);
        if (l >= TERRAIN_COARSE_LEVEL && tp.tile != TERRAIN_NO_TILE) {
            const bvec2 slide = flat_edge(t, tp.tile, p);
            if (!any(slide)) break;
            odd *= vec2(slide);
        }
        if (odd.x > 0.0 || odd.y > 0.0) {
            p -= odd * step * k;
            h = terrain_level_height(t, tp.tile, min(level, TERRAIN_COARSE_LEVEL), p);
        }
        if (k < 1.0) break;
    }

    v_patch = patch_index;
    gl_Position = pc.camera.curr_view_proj * vec4(p.x, h, p.y, 1.0);
}
