#ifndef EYE_LIDS_GLSL
#define EYE_LIDS_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"

const uint EYE_LID_DIRECTIONS = 8u;
const uint EYE_LID_STEPS = 6u;
const uint EYE_LID_REFINE = 3u;
const float EYE_LID_RANGE = 0.0065;
const float EYE_LID_PIXELS = 4.0;
const float EYE_LID_DEPTH = 0.012;
const float EYE_LID_SHADE = 1.5;
const float EYE_LID_UPPER = 0.85;
const float EYE_TEAR_WIDTH = 0.0007;
const float EYE_TEAR_BEND = 1.6;
const float EYE_EDGE_WIDTH = 0.0016;
const float EYE_CORNER_MIN = 0.0022;
const float EYE_CORNER_MAX = 0.0055;
const vec3 EYE_EDGE_COLOR = vec3(0.86, 0.60, 0.55);
const vec3 EYE_CORNER_FLESH = vec3(0.90, 0.48, 0.43);

struct EyeLids {
    float open;
    float tear;
    vec3 normal;
    vec3 tint;
};

bool eye_lid_at(ivec2 p_pixel, float p_depth) {
    if (gbuffer_model(gbuffer_unpack_bits(texelFetch(u_textures[pc.surface_index], p_pixel, 0).w)) != GB_MODEL_SKIN) return false;
    return abs(camera_linear_depth(pc.camera, texelFetch(u_textures[pc.depth_index], p_pixel, 0).r) - p_depth) < EYE_LID_DEPTH;
}

EyeLids eye_lids(ivec2 p_pixel, float p_depth, vec3 p_n, float p_iris) {
    EyeLids lids = EyeLids(1.0, 0.0, p_n, vec3(1.0));
    const float pixel = p_depth * 2.0 * pc.camera.tan_half_fov_y / float(pc.height);
    const float reach = EYE_LID_RANGE / pixel;
    const float near = smoothstep(EYE_LID_PIXELS, EYE_LID_PIXELS * 2.5, reach);
    if (near <= 0.0) return lids;
    const ivec2 size = ivec2(pc.width, pc.height);
    const float noise = interleaved_noise(vec2(p_pixel) + 5.588238 * float(pc.frame & 63u));
    const float jitter = fract(noise * 7.13 + 0.31);
    const vec2 rise = (pc.camera.curr_view_proj * vec4(0.0, 1.0, 0.0, 0.0)).xy * vec2(size);
    const vec2 up = rise / max(length(rise), 1e-4);
    float range[EYE_LID_DIRECTIONS];
    float shade = 0.0;
    float total = 0.0;
    float nearest = EYE_LID_RANGE;
    vec2 toward = vec2(0.0);
    for (uint i = 0u; i < EYE_LID_DIRECTIONS; i++) {
        const float a = (float(i) + noise) * (2.0 * PI / float(EYE_LID_DIRECTIONS));
        const vec2 dir = vec2(cos(a), sin(a));
        range[i] = EYE_LID_RANGE;
        float last = 0.0;
        for (uint k = 0u; k < EYE_LID_STEPS; k++) {
            const float s = (float(k) + 0.25 + 0.75 * jitter) / float(EYE_LID_STEPS);
            const float at = max(reach * s * s, float(k) + 1.0);
            const ivec2 q = p_pixel + ivec2(round(dir * at));
            if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, size))) break;
            if (!eye_lid_at(q, p_depth)) {
                last = at;
                continue;
            }
            float inside = last;
            float outside = at;
            for (uint b = 0u; b < EYE_LID_REFINE && outside - inside > 1.0; b++) {
                const float middle = 0.5 * (inside + outside);
                if (eye_lid_at(p_pixel + ivec2(round(dir * middle)), p_depth)) outside = middle;
                else inside = middle;
            }
            range[i] = min(0.5 * (inside + outside) * pixel, EYE_LID_RANGE);
            break;
        }
        const float block = 1.0 - range[i] / EYE_LID_RANGE;
        const float weight = 1.0 + EYE_LID_UPPER * dot(dir, up);
        shade += block * block * weight;
        total += 1.0;
        toward += dir * (block * block * block * block);
        nearest = min(nearest, range[i]);
    }
    float narrow = 2.0 * EYE_LID_RANGE;
    for (uint i = 0u; i < EYE_LID_DIRECTIONS / 2u; i++) narrow = min(narrow, range[i] + range[i + EYE_LID_DIRECTIONS / 2u]);
    lids.open = mix(1.0, exp(-EYE_LID_SHADE * 2.0 * shade / total), near);
    const float white = 1.0 - p_iris;
    lids.tint = mix(lids.tint, EYE_EDGE_COLOR, (1.0 - smoothstep(0.0, EYE_EDGE_WIDTH, nearest)) * (0.7 * near * white));
    lids.tint = mix(lids.tint, EYE_CORNER_FLESH, (1.0 - smoothstep(EYE_CORNER_MIN, EYE_CORNER_MAX, narrow)) * (0.8 * near * white));
    const float lean = length(toward);
    if (lean > 1e-3) {
        const float edge = clamp(1.0 - nearest / EYE_TEAR_WIDTH, 0.0, 1.0) * smoothstep(1.0, 3.0, EYE_TEAR_WIDTH / pixel);
        const vec2 dir = toward / lean;
        const vec3 lid = normalize(pc.camera.ray_dx.xyz) * dir.x + normalize(pc.camera.ray_dy.xyz) * dir.y;
        lids.tear = edge;
        lids.normal = normalize(p_n - lid * (EYE_TEAR_BEND * edge * edge));
    }
    return lids;
}

#endif
