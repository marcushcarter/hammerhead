#ifndef SHADE_EYE_GLSL
#define SHADE_EYE_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"
#include "lighting/shade_types.glsl"
#include "lighting/eye.glsl"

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

const float EYE_SUN_MAX = 24.0;
const float EYE_LID_KEY = 0.65;
const float EYE_TEAR_ALPHA = 0.22;

ShadeResult shade_eye(ShadePoint p_s, ShadeLight p_light, EyeLids p_lids, float p_radius, float p_iris) {
    const vec3 wet_n = p_lids.normal;
    const float open = p_s.ao * p_light.screen.open;
    const float mirror_f = eye_fresnel(max(dot(wet_n, p_s.v), 0.05));
    const float wet_l = clamp(dot(wet_n, p_light.l), 0.0, 1.0);
    const float wet_open = mix(open * p_lids.open, open, p_lids.tear);
    const float softbox = pc.direct_light.angular_radius;
    vec3 key = eye_sclera_light(dot(p_s.body_n, p_light.l));
    vec3 sky = p_light.ambient;
    if (p_iris > 0.0) {
        const vec3 hit = eye_iris_hit(-p_s.v, p_s.n, p_s.axis, p_radius);
        key = mix(key, vec3(eye_iris_light(p_s.axis, hit, p_light.l, p_s.metallic * 2.0 - 1.0, p_s.model_value)), p_iris);
        sky = mix(sky, far_light(eye_sky_normal(p_s.axis, hit)) * mix(1.0, eye_sky_scale(length(hit)), p_s.model_value), p_iris);
    }
    ShadeResult r;
    r.scatter = EYE_SCATTER * (1.0 - p_iris);
    r.irradiance = (p_light.sun * key * (mix(1.0, p_lids.open, EYE_LID_KEY) / PI) + (sky * p_light.screen.open + p_light.screen.near) * p_lids.open) * p_lids.tint * (p_s.ao * (1.0 - mirror_f));
    r.radiance = vec3(0.0);
    if (softbox > EYE_SOFTBOX_MIN) {
        r.radiance = p_light.sun * (min(mirror_f / (PI * softbox * softbox), EYE_SUN_MAX) * (1.0 - smoothstep(softbox * 0.85, softbox * 1.1, length(p_light.mirror - p_light.l))));
    } else if (wet_l > 0.0 && p_light.shadow > 0.0) {
        const float alpha = max(brdf_alpha(p_s.roughness, light_alpha()), EYE_TEAR_ALPHA * min(p_lids.tear * 8.0, 1.0));
        r.radiance = min(brdf_specular(wet_n, p_s.v, p_light.l, vec3(EYE_F0), alpha) * wet_l, vec3(EYE_SUN_MAX)) * p_light.sun;
    }
    if (pc.reflections != 0u) {
        const vec3 traced = eye_reflection(p_s.pixel, p_s.world, p_s.linear, p_light.mirror, p_light.reflection, wet_open, far_light(-p_light.mirror) + p_light.sun * 0.1);
        r.radiance += mix(traced, max(p_light.reflection, p_light.ambient) * p_s.ao, p_lids.tear) * mirror_f;
    }
    return r;
}

#endif
