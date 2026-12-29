#ifndef CONTACT_SHADOW_GLSL
#define CONTACT_SHADOW_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"

const uint CONTACT_STEPS = 10u;
const float CONTACT_LENGTH = 0.014;
const float CONTACT_THICKNESS = 0.008;
const float CONTACT_PIXELS = 8.0;
const float CONTACT_SOFTNESS = 0.05;

float contact_shadow(ivec2 p_pixel, vec3 p_world, float p_depth, vec3 p_n, vec3 p_l) {
    const float pixel = p_depth * 2.0 * pc.camera.tan_half_fov_y / float(pc.height);
    const float near = smoothstep(CONTACT_PIXELS, CONTACT_PIXELS * 2.5, CONTACT_LENGTH / pixel);
    if (near <= 0.0) return 1.0;
    const float noise = interleaved_noise(vec2(p_pixel) + 5.588238 * float(pc.frame & 63u));
    const float turn = 2.0 * PI * noise;
    const vec3 side = normalize(cross(p_l, abs(p_l.y) < 0.95 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    const float spread = max(CONTACT_SOFTNESS, pc.direct_light.angular_radius) * sqrt(fract(noise * 13.7 + 0.19));
    const vec3 dir = normalize(p_l + (side * cos(turn) + cross(p_l, side) * sin(turn)) * spread);
    const float bias = 0.0003 + pixel;
    const vec4 start = pc.camera.curr_view_proj * vec4(p_world + p_n * bias, 1.0);
    const vec4 stride = pc.camera.curr_view_proj * vec4(dir * CONTACT_LENGTH, 0.0);
    const vec2 size = vec2(pc.width, pc.height);
    const float jitter = fract(noise * 5.31 + 0.47);
    for (uint i = 0u; i < CONTACT_STEPS; i++) {
        const float s = (float(i) + jitter) / float(CONTACT_STEPS);
        const vec4 clip = start + stride * (s * (0.3 + 0.7 * s));
        if (clip.w <= 0.0) break;
        const vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) break;
        const float raw = texelFetch(u_textures[pc.depth_index], ivec2(uv * size), 0).r;
        if (raw == 0.0) continue;
        const float gap = clip.w - camera_linear_depth(pc.camera, raw);
        if (gap > bias && gap < CONTACT_THICKNESS) return 1.0 - near * (1.0 - smoothstep(0.7, 1.0, s));
    }
    return 1.0;
}

#endif
