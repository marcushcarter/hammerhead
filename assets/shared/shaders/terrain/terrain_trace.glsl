#ifndef TERRAIN_TRACE_GLSL
#define TERRAIN_TRACE_GLSL

#include "terrain/terrain.glsl"

const float TERRAIN_TRACE_TILE = float(TERRAIN_TILE_QUADS);
const uint TERRAIN_TRACE_LEAVES = 32u;
const float TERRAIN_TRACE_LEAF = float(TERRAIN_TILE_QUADS) / float(TERRAIN_TRACE_LEAVES);
const uint TERRAIN_TRACE_SAMPLES = 8u;
const uint TERRAIN_TRACE_BISECT = 6u;
const float TERRAIN_TRACE_PAD = 0.05;
const float TERRAIN_TRACE_FAR = 3.0e38;

vec2 terrain_trace_range(TerrainBuffer p_t, float p_base, uint p_node) {
    const uint w = p_t.bounds.data[p_node];
    return vec2(p_base + float(w & 0xFFFFu) * p_t.height_scale - TERRAIN_TRACE_PAD, p_base + float(w >> 16u) * p_t.height_scale + TERRAIN_TRACE_PAD);
}

float terrain_trace_exit(vec2 p_so, vec2 p_sd, vec2 p_cell, float p_size) {
    float t = TERRAIN_TRACE_FAR;
    if (p_sd.x > 0.0) t = min(t, ((p_cell.x + 1.0) * p_size - p_so.x) / p_sd.x);
    else if (p_sd.x < 0.0) t = min(t, (p_cell.x * p_size - p_so.x) / p_sd.x);
    if (p_sd.y > 0.0) t = min(t, ((p_cell.y + 1.0) * p_size - p_so.y) / p_sd.y);
    else if (p_sd.y < 0.0) t = min(t, (p_cell.y * p_size - p_so.y) / p_sd.y);
    return t;
}

bool terrain_trace_overlap(vec3 p_o, vec3 p_d, float p_a, float p_b, vec2 p_range) {
    const float ya = p_o.y + p_d.y * p_a;
    const float yb = p_o.y + p_d.y * p_b;
    return min(ya, yb) <= p_range.y && max(ya, yb) >= p_range.x;
}

float terrain_trace_gap(TerrainBuffer p_t, uint p_tile, uint p_level, vec3 p_o, vec3 p_d, vec2 p_so, vec2 p_sd, float p_at) {
    return p_o.y + p_d.y * p_at - terrain_level_height(p_t, p_tile, p_level, p_so + p_sd * p_at);
}

bool terrain_trace_leaf(TerrainBuffer p_t, uint p_tile, uint p_level, vec3 p_o, vec3 p_d, vec2 p_so, vec2 p_sd, float p_a, float p_b, out float r_t) {
    const float step = float(1u << p_level);
    const uint count = clamp(uint(ceil((p_b - p_a) * length(p_sd) / (step * 0.5))), 1u, TERRAIN_TRACE_SAMPLES);
    float prev_t = p_a;
    float prev = terrain_trace_gap(p_t, p_tile, p_level, p_o, p_d, p_so, p_sd, p_a);
    for (uint i = 1u; i <= count; i++) {
        const float t = mix(p_a, p_b, float(i) / float(count));
        const float gap = terrain_trace_gap(p_t, p_tile, p_level, p_o, p_d, p_so, p_sd, t);
        if (prev >= 0.0 && gap < 0.0) {
            float lo = prev_t;
            float hi = t;
            for (uint k = 0u; k < TERRAIN_TRACE_BISECT; k++) {
                const float mid = 0.5 * (lo + hi);
                if (terrain_trace_gap(p_t, p_tile, p_level, p_o, p_d, p_so, p_sd, mid) >= 0.0) lo = mid;
                else hi = mid;
            }
            r_t = 0.5 * (lo + hi);
            return true;
        }
        prev = gap;
        prev_t = t;
    }
    return false;
}

bool terrain_trace_tile(TerrainBuffer p_t, uint p_tile, vec2 p_cell, vec3 p_o, vec3 p_d, vec2 p_so, vec2 p_sd, float p_a, float p_b, out float r_t) {
    const TerrainTile entry = p_t.tile_table.data[p_tile];
    const uint level = terrain_tile_level(entry);
    const vec2 tile_origin = p_cell * TERRAIN_TRACE_TILE;
    const vec2 lo = p_so - tile_origin;
    const uint leaf_base = TERRAIN_GRID_CELLS + p_t.tile_count + p_tile * TERRAIN_TRACE_LEAVES * TERRAIN_TRACE_LEAVES;
    float t = p_a;
    for (uint guard = 0u; guard < 2u * TERRAIN_TRACE_LEAVES + 2u && t < p_b; guard++) {
        const vec2 s = lo + p_sd * mix(t, p_b, 1e-4);
        const vec2 cell = clamp(floor(s / TERRAIN_TRACE_LEAF), vec2(0.0), vec2(float(TERRAIN_TRACE_LEAVES - 1u)));
        const float exit = max(min(p_b, terrain_trace_exit(lo, p_sd, cell, TERRAIN_TRACE_LEAF)), t);
        const uint node = leaf_base + uint(cell.y) * TERRAIN_TRACE_LEAVES + uint(cell.x);
        if (terrain_trace_overlap(p_o, p_d, t, exit, terrain_trace_range(p_t, entry.base, node))) {
            if (terrain_trace_leaf(p_t, p_tile, level, p_o, p_d, p_so, p_sd, t, exit, r_t)) return true;
        }
        if (exit >= p_b) break;
        t = exit;
    }
    return false;
}

bool terrain_trace(TerrainBuffer p_t, vec3 p_o, vec3 p_d, float p_tmax, out float r_t) {
    r_t = p_tmax;
    if (p_t.height_scale <= 0.0) return false;
    const float plane = p_d.y < 0.0 && p_o.y >= p_t.ground ? (p_t.ground - p_o.y) / p_d.y : TERRAIN_TRACE_FAR;
    const float extent = float(TERRAIN_GRID_HALF) * TERRAIN_TRACE_TILE;
    const vec3 inv = 1.0 / p_d;
    const vec3 ta = (vec3(-extent, p_t.height_lo - TERRAIN_TRACE_PAD, -extent) - p_o) * inv;
    const vec3 tb = (vec3(extent, p_t.height_hi + TERRAIN_TRACE_PAD, extent) - p_o) * inv;
    const vec3 tn = min(ta, tb);
    const vec3 tf = max(ta, tb);
    const float slab1 = min(tf.y, p_tmax);
    if (max(tn.y, 0.0) > slab1) return false;
    const float grid0 = max(max(tn.x, tn.z), 0.0);
    const float grid1 = min(tf.x, tf.z);
    if (p_t.tile_count == 0u || grid0 > grid1 || plane < grid0) {
        r_t = min(plane, p_tmax);
        return plane <= p_tmax;
    }

    const float t1 = min(slab1, grid1);
    float t = max(tn.y, grid0);
    for (uint guard = 0u; guard < 2u * uint(TERRAIN_GRID_TILES) + 2u && t < t1; guard++) {
        const vec2 s = p_o.xz + p_d.xz * mix(t, t1, 1e-4);
        const vec2 cell = clamp(floor(s / TERRAIN_TRACE_TILE), vec2(-float(TERRAIN_GRID_HALF)), vec2(float(TERRAIN_GRID_HALF) - 1.0));
        const float exit = max(min(t1, terrain_trace_exit(p_o.xz, p_d.xz, cell, TERRAIN_TRACE_TILE)), t);
        const uint tile = terrain_cell_tile(p_t, ivec2(cell));
        if (tile == TERRAIN_NO_TILE) {
            if (plane <= exit) {
                r_t = max(plane, t);
                return true;
            }
        } else if (terrain_trace_overlap(p_o, p_d, t, exit, terrain_trace_range(p_t, p_t.tile_table.data[tile].base, TERRAIN_GRID_CELLS + tile))) {
            if (terrain_trace_tile(p_t, tile, cell, p_o, p_d, p_o.xz, p_d.xz, t, exit, r_t)) return true;
        }
        if (exit >= t1) break;
        t = exit;
    }
    if (grid1 < slab1 && plane <= p_tmax) {
        r_t = max(plane, grid1);
        return true;
    }
    r_t = p_tmax;
    return false;
}

#endif
