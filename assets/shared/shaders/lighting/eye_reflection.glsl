#ifndef EYE_REFLECTION_GLSL
#define EYE_REFLECTION_GLSL

#include "common/noise.glsl"

const uint EYE_TRACE_STEPS = 8u;
const float EYE_TRACE_LENGTH = 0.045;
const float EYE_TRACE_THICKNESS = 0.02;
const float EYE_TRACE_BIAS = 0.0006;
const float EYE_TRACE_PIXELS = 10.0;

vec3 eye_reflection(ivec2 p_pixel, vec3 p_world, float p_depth, vec3 p_dir, vec3 p_sky, float p_open, vec3 p_light) {
    const float pixel = p_depth * 2.0 * pc.camera.tan_half_fov_y / float(pc.height);
    const float near = smoothstep(EYE_TRACE_PIXELS, EYE_TRACE_PIXELS * 3.0, EYE_TRACE_LENGTH / pixel);
    const vec3 plain = p_sky * p_open;
    if (near <= 0.0) return plain;
    const float jitter = interleaved_noise(vec2(p_pixel) + 5.588238 * float(pc.frame & 63u));
    const vec4 start = pc.camera.curr_view_proj * vec4(p_world, 1.0);
    const vec4 stride = pc.camera.curr_view_proj * vec4(p_dir * EYE_TRACE_LENGTH, 0.0);
    const vec2 size = vec2(pc.width, pc.height);
    vec3 traced = p_sky;
    for (uint i = 0u; i < EYE_TRACE_STEPS; i++) {
        const float s = (float(i) + jitter + 0.15) / float(EYE_TRACE_STEPS);
        const vec4 clip = start + stride * (s * s);
        if (clip.w <= 0.0) break;
        const vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) break;
        const ivec2 q = ivec2(uv * size);
        const float raw = texelFetch(u_textures[pc.depth_index], q, 0).r;
        if (raw == 0.0) continue;
        const float gap = clip.w - camera_linear_depth(pc.camera, raw);
        if (gap < EYE_TRACE_BIAS || gap > EYE_TRACE_THICKNESS) continue;
        if (gbuffer_model(gbuffer_unpack_bits(texelFetch(u_textures[pc.surface_index], q, 0).w)) == GB_MODEL_EYE) continue;
        traced = mix(srgb_to_linear(texelFetch(u_textures[pc.albedo_index], q, 0).rgb) * p_light, p_sky, smoothstep(0.6, 1.0, s));
        break;
    }
    return mix(plain, traced, near);
}

#endif
