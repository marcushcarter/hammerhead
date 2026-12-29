#ifndef EYE_GLSL
#define EYE_GLSL

#include "shading/brdf.glsl"
#include "shading/eye_light.glsl"

const float EYE_F0 = 0.0207;
const float EYE_ETA = 1.0 / 1.336;
const float EYE_DEPTH = 0.56;
const float EYE_REFRACT_COS_MIN = 0.2;
const float EYE_SLOPE_MAX = 0.98;
const float EYE_BOWL = 0.25;
const float EYE_SKY_OPEN = 0.6;
const float EYE_AXIS_BLEND = 0.3;
const vec3 EYE_WRAP = vec3(0.30, 0.18, 0.12);
const float EYE_SCATTER = 0.35;
const float EYE_IRIS_SLOPE = 0.45;

float eye_slope(float p_radius) { return max(min(EYE_IRIS_SLOPE * p_radius, EYE_SLOPE_MAX), min(p_radius * (0.9 - 0.25 * p_radius), 0.65)); }

float eye_fresnel(float p_cos) { return brdf_fresnel(vec3(EYE_F0), p_cos).x; }

vec3 eye_radial(vec3 p_n, vec3 p_axis) {
    const vec3 radial = p_n - p_axis * dot(p_n, p_axis);
    const float len2 = dot(radial, radial);
    return len2 > 1e-8 ? radial * inversesqrt(len2) : vec3(0.0);
}

float eye_depth(float p_depth, float p_radius) { return p_depth * (1.0 - 0.78 * p_radius * p_radius); }

vec3 eye_iris_hit(vec3 p_view, vec3 p_n, vec3 p_axis, float p_radius) {
    const vec3 ray = refract(p_view, p_n, EYE_ETA);
    const float down = dot(ray, p_axis);
    const vec3 hit = eye_radial(p_n, p_axis) * p_radius + (ray - p_axis * down) * (eye_depth(EYE_DEPTH, min(p_radius, 1.0)) / max(-down, EYE_REFRACT_COS_MIN));
    return hit / max(length(hit), 1.0);
}

float eye_light_texel(int p_index) { return float((EYE_LIGHT[p_index >> 2] >> ((p_index & 3) * 8)) & 0xFFu) * (1.0 / 255.0); }

float eye_light(float p_radius, float p_toward, float p_cos) {
    const vec3 at = clamp(vec3(p_radius, p_toward * 0.5 + 0.5, (p_cos - EYE_LIGHT_COS_MIN) / (1.0 - EYE_LIGHT_COS_MIN)), 0.0, 1.0) * vec3(EYE_LIGHT_RADII - 1, EYE_LIGHT_SIDES - 1, EYE_LIGHT_ANGLES - 1);
    const ivec3 base = min(ivec3(at), ivec3(EYE_LIGHT_RADII, EYE_LIGHT_SIDES, EYE_LIGHT_ANGLES) - 2);
    const vec3 f = at - vec3(base);
    float sum = 0.0;
    for (int i = 0; i < 8; i++) {
        const ivec3 o = ivec3(i & 1, (i >> 1) & 1, i >> 2);
        const ivec3 q = base + o;
        const vec3 w = mix(1.0 - f, f, vec3(o));
        sum += eye_light_texel((q.z * EYE_LIGHT_SIDES + q.y) * EYE_LIGHT_RADII + q.x) * (w.x * w.y * w.z);
    }
    return sum * sum * EYE_LIGHT_PEAK * smoothstep(EYE_LIGHT_COS_MIN, EYE_LIGHT_COS_MIN + 0.1, p_cos);
}

float eye_iris_light(vec3 p_axis, vec3 p_hit, vec3 p_l, float p_fiber, float p_strength) {
    const float up = dot(p_axis, p_l);
    const vec3 side = p_l - p_axis * up;
    const float radius = length(p_hit);
    const float toward = dot(p_hit, side) / max(radius * length(side), 1e-4);
    const vec3 inside = side * EYE_ETA;
    const vec3 around = cross(p_axis, p_hit / max(radius, 1e-3));
    const float tilt = (p_fiber * dot(around, inside) + EYE_BOWL * dot(p_hit, inside)) / sqrt(max(1.0 - dot(inside, inside), 0.1));
    return mix(max(up, 0.0), eye_light(radius, toward, up), p_strength) * clamp(1.0 - tilt, 0.2, 1.8);
}

vec3 eye_body(vec3 p_n, vec3 p_axis, float p_radius) {
    const float slope = eye_slope(p_radius);
    const vec3 smoothed = slope < 0.88 ? p_axis * sqrt(1.0 - slope * slope) + eye_radial(p_n, p_axis) * slope : p_n;
    return normalize(mix(smoothed, p_axis, EYE_AXIS_BLEND));
}

vec3 eye_sclera_light(float p_body_l) { return clamp((p_body_l + EYE_WRAP) / ((1.0 + EYE_WRAP) * (1.0 + EYE_WRAP)), vec3(0.0), vec3(1.0)); }

float eye_sky_scale(float p_radius) {
    const float r2 = p_radius * p_radius;
    return max(EYE_LIGHT_SKY.x + r2 * (EYE_LIGHT_SKY.y + r2 * EYE_LIGHT_SKY.z), 0.0) * EYE_SKY_OPEN;
}

vec3 eye_sky_normal(vec3 p_axis, vec3 p_hit) { return normalize(p_axis + p_hit * (EYE_LIGHT_LEAN.x + EYE_LIGHT_LEAN.y * length(p_hit))); }

#endif
