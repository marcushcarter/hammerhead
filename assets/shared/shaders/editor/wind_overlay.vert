#version 460
#include "editor/wind_overlay_common.glsl"
#include "editor/debug_palette.glsl"

layout(location = 0) out vec4 v_color;
layout(location = 1) out float v_side;

const vec2 CORNERS[6] = vec2[](vec2(0.0, -1.0), vec2(0.0, 1.0), vec2(1.0, -1.0), vec2(1.0, -1.0), vec2(0.0, 1.0), vec2(1.0, 1.0));
const float ARROW_LIFT = 1.0;
const float ARROW_LENGTH = 0.85;
const float ARROW_MIN_STRENGTH = 0.15;
const float HEAD_LENGTH = 0.35;
const float HEAD_WIDTH = 0.2;
const float SPACING_PER_HEIGHT = 0.08;
const float FORWARD_SHIFT = 0.35;
const float FADE_START = 0.7;
const float MIN_SPEED = 1e-3;

bool ground_height(vec2 p_xz, out float r_height) {
    r_height = 0.0;
    if (pc.has_terrain == 0u) return true;
    const vec4 origin = pc.terrain.origin_spacing;
    const vec2 p = (p_xz - origin.xz) / origin.w;
    const vec2 limit = vec2(pc.terrain.samples_x - 1u, pc.terrain.samples_y - 1u);
    float step;
    r_height = origin.y + terrain_height(pc.terrain, clamp(p, vec2(0.0), limit), step);
    return all(greaterThanEqual(p, vec2(0.0))) && all(lessThanEqual(p, limit));
}

void main() {
    v_color = vec4(0.0);
    v_side = 0.0;
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);

    const vec3 eye = pc.camera.position.xyz;
    const int grid = int(pc.grid);
    const float half_grid = float(grid) * 0.5;
    float eye_ground;
    ground_height(eye.xz, eye_ground);
    const float spacing = exp2(ceil(log2(max(abs(eye.y - eye_ground) * SPACING_PER_HEIGHT, 1.0))));
    const vec2 center = floor(eye.xz / spacing + pc.camera.ray_base.xz * float(grid) * FORWARD_SHIFT);
    const vec2 cell = vec2(ivec2(gl_InstanceIndex % grid, gl_InstanceIndex / grid) - grid / 2);

    vec3 p = vec3(0.0);
    p.xz = (center + cell) * spacing;
    if (!ground_height(p.xz, p.y)) return;
    p.y += ARROW_LIFT;

    const vec3 wind = wind_at(pc.wind, p);
    const float speed = length(wind);
    if (speed < MIN_SPEED) return;
    const float strength = clamp(speed / max(length(pc.wind.velocity) * pc.wind.gust_max, MIN_SPEED), 0.0, 1.0);
    const vec3 dir = wind / speed;
    const float size = spacing * ARROW_LENGTH * max(strength, ARROW_MIN_STRENGTH);
    const vec3 tail = p - dir * size * 0.5;
    const vec3 tip = p + dir * size * 0.5;

    const uint segment = uint(gl_VertexIndex) / 6u;
    const vec2 corner = CORNERS[uint(gl_VertexIndex) % 6u];
    vec3 from = tail;
    vec3 to = tip;
    if (segment > 0u) {
        const vec3 across = cross(dir, eye - tip);
        const vec3 side = across / max(length(across), 1e-6);
        from = tip;
        to = tip - dir * size * HEAD_LENGTH + side * size * (segment == 1u ? HEAD_WIDTH : -HEAD_WIDTH);
    }

    vec4 a = pc.camera.curr_view_proj * vec4(from, 1.0);
    vec4 b = pc.camera.curr_view_proj * vec4(to, 1.0);
    a.xy -= pc.camera.jitter.xy * a.w;
    b.xy -= pc.camera.jitter.xy * b.w;
    const float near_w = pc.camera.near_z;
    if (a.w < near_w || b.w < near_w) return;

    const vec2 half_size = vec2(pc.out_size) * 0.5;
    const vec2 delta = (b.xy / b.w - a.xy / a.w) * half_size;
    const float len = length(delta);
    const vec2 along = len > 1e-4 ? delta / len : vec2(1.0, 0.0);
    const float extent = ARROW_HALF_WIDTH_PX + ARROW_AA_PX;
    vec4 clip = corner.x > 0.5 ? b : a;
    clip.xy += vec2(-along.y, along.x) * corner.y * extent / half_size * clip.w;

    const float fade = 1.0 - smoothstep(FADE_START, 1.0, length(cell) / half_grid);
    v_color = vec4(color_map_heat(strength), fade);
    v_side = corner.y * extent;
    gl_Position = clip;
}
