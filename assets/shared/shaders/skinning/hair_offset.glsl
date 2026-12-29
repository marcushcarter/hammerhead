#ifndef HAIR_OFFSET_GLSL
#define HAIR_OFFSET_GLSL

#include "geometry/instances.glsl"

const float HAIR_GAP_STEPS = 4096.0;
const float HAIR_GAP_SLOPE_MIN = 0.2;
const float HAIR_PUSH_MAX = 6.25;

vec4 hair_offset_point(JointBuffer p_rows, uint p_base, uint p_frame, uint p_index) {
    return p_rows.data[(p_base + 1u + p_index / 3u) * 6u + p_frame + p_index % 3u];
}

struct HairGrid {
    vec3 lo;
    vec3 density;
    uvec3 dims;
    float gap_min;
    float gap_step;
    float clearance;
};

struct HairMove {
    vec3 offset;
    mat3 slope;
    float gap;
    float rest_gap;
    vec3 gap_slope;
};

HairGrid hair_grid(JointBuffer p_rows, uint p_base) {
    const vec4 lo = p_rows.data[p_base * 6u];
    const vec4 hi = p_rows.data[p_base * 6u + 1u];
    const vec4 size = p_rows.data[p_base * 6u + 2u];
    const uvec3 dims = uvec3(size.xyz + 0.5);
    return HairGrid(lo.xyz, vec3(dims - 1u) / (hi.xyz - lo.xyz), dims, lo.w, hi.w, size.w);
}

HairMove hair_offset(JointBuffer p_rows, HairGrid p_grid, uint p_base, uint p_frame, vec3 p_bind) {
    const vec3 density = p_grid.density;
    const uvec3 dims = p_grid.dims;
    const vec3 at = clamp((p_bind - p_grid.lo) * density, vec3(0.0), vec3(dims - 1u));
    const uvec3 cell = min(uvec3(at), dims - 2u);
    const vec3 f = at - vec3(cell);
    const uint row = dims.x;
    const uint layer = dims.x * dims.y;
    const uint first = cell.x + cell.y * row + cell.z * layer;

    const vec4 a = hair_offset_point(p_rows, p_base, p_frame, first);
    const vec4 b = hair_offset_point(p_rows, p_base, p_frame, first + 1u);
    const vec4 c = hair_offset_point(p_rows, p_base, p_frame, first + row);
    const vec4 d = hair_offset_point(p_rows, p_base, p_frame, first + row + 1u);
    const vec4 e = hair_offset_point(p_rows, p_base, p_frame, first + layer);
    const vec4 g = hair_offset_point(p_rows, p_base, p_frame, first + layer + 1u);
    const vec4 h = hair_offset_point(p_rows, p_base, p_frame, first + layer + row);
    const vec4 i = hair_offset_point(p_rows, p_base, p_frame, first + layer + row + 1u);

    const vec3 ab = mix(a.xyz, b.xyz, f.x);
    const vec3 cd = mix(c.xyz, d.xyz, f.x);
    const vec3 eg = mix(e.xyz, g.xyz, f.x);
    const vec3 hi_x = mix(h.xyz, i.xyz, f.x);
    HairMove move;
    move.slope[0] = mix(mix(b.xyz - a.xyz, d.xyz - c.xyz, f.y), mix(g.xyz - e.xyz, i.xyz - h.xyz, f.y), f.z) * density.x;
    move.slope[1] = mix(cd - ab, hi_x - eg, f.z) * density.y;
    move.slope[2] = (mix(eg, hi_x, f.y) - mix(ab, cd, f.y)) * density.z;
    move.offset = mix(mix(ab, cd, f.y), mix(eg, hi_x, f.y), f.z);

    const vec4 near_w = vec4(a.w, b.w, c.w, d.w);
    const vec4 far_w = vec4(e.w, g.w, h.w, i.w);
    const vec4 near_rest = floor(near_w / HAIR_GAP_STEPS);
    const vec4 far_rest = floor(far_w / HAIR_GAP_STEPS);
    const vec4 near_gap = near_w - near_rest * HAIR_GAP_STEPS;
    const vec4 far_gap = far_w - far_rest * HAIR_GAP_STEPS;
    const vec4 rest = mix(near_rest, far_rest, f.z);
    const vec4 gap = mix(near_gap, far_gap, f.z);
    const vec4 across = far_gap - near_gap;
    const vec2 low = mix(gap.xz, gap.yw, f.x);
    const vec2 side = mix(across.xz, across.yw, f.x);
    move.gap = p_grid.gap_min + p_grid.gap_step * mix(low.x, low.y, f.y);
    move.rest_gap = p_grid.gap_min + p_grid.gap_step * mix(mix(rest.x, rest.y, f.x), mix(rest.z, rest.w, f.x), f.y);
    move.gap_slope = p_grid.gap_step * density * vec3(mix(gap.y - gap.x, gap.w - gap.z, f.y), low.y - low.x, mix(side.x, side.y, f.y));
    return move;
}

vec3 hair_push(HairGrid p_grid, HairMove p_move, vec3 p_out) {
    if (dot(p_move.gap_slope, p_move.gap_slope) < HAIR_GAP_SLOPE_MIN * HAIR_GAP_SLOPE_MIN) return vec3(0.0);
    const vec3 n = normalize(p_out);
    const float push = min(p_move.rest_gap, p_grid.clearance) - p_move.gap;
    return n * clamp(push, 0.0, p_grid.clearance * HAIR_PUSH_MAX);
}

#endif
