#ifndef HAIR_SURFACE_GLSL
#define HAIR_SURFACE_GLSL

#include "material/material.glsl"

const float HAIR_STRAND_TILT = 0.35;
const float HAIR_PLAIN_OPEN = 0.36;
const float HAIR_STRIP_THIN = 0.42;
const vec2 HAIR_STRIP_EDGE = vec2(0.2, 0.65);
const float HAIR_DITHER_RANGE = 0.96;
const float HAIR_DITHER_BIAS = 0.02;

struct HairSample {
    vec3 color;
    float open;
    float tilt;
};

vec2 hair_flow_direction(vec4 p_flow) { return vec2(p_flow.x * 2.0 - 1.0, 1.0 - p_flow.y * 2.0); }

vec2 hair_anisotropy_direction(vec4 p_anisotropy) { return p_anisotropy.xy * 2.0 - 1.0; }

float hair_anisotropy_roughness(Material p_m, float p_strength, float p_roughness) { return mix(1.0, p_roughness, p_strength * material_metallic(p_m)); }

vec3 hair_tangent(vec2 p_direction, float p_strand, vec3 p_n, vec3 p_t, vec3 p_b) {
    const vec3 along = -(p_t * p_direction.x + p_b * p_direction.y);
    const vec3 t = dot(along, along) > 1e-3 ? normalize(along) : p_b;
    return normalize(t + p_n * ((p_strand - 0.5) * HAIR_STRAND_TILT));
}

float hair_shade(Material p_m, vec2 strand_root) {
    const vec2 strength = unpackUnorm4x8(p_m.model_params).xy;
    const vec2 shade = mix(vec2(1.0), vec2(0.45, 0.55) + vec2(1.15, 0.75) * strand_root, strength);
    return shade.x * shade.y;
}

HairSample hair_sample(Material p_m, vec4 p_flow, vec3 p_base) {
    if (!material_has(p_m, MATERIAL_FLAG_HAIR_STRIPS)) return HairSample(vec3(hair_shade(p_m, p_flow.ba)), HAIR_PLAIN_OPEN, p_flow.z);
    const float open = mix(1.0, p_flow.a * p_flow.a, unpackUnorm4x8(p_m.model_params).y);
    return HairSample(p_base * (1.3 / (0.34 + 0.8 * clamp(open / 0.22, 0.0, 1.2))), 0.05 + 0.95 * open, 0.5);
}

float hair_coverage(Material p_m, float p_alpha) {
    const float coverage = clamp(p_alpha / max(2.0 * p_m.alpha_cutoff, 1e-3), 0.0, 1.0);
    if (!material_has(p_m, MATERIAL_FLAG_HAIR_STRIPS)) return coverage;
    const float thinned = 1.0 - pow(1.0 - min(coverage, 0.995), HAIR_STRIP_THIN);
    return clamp((thinned - HAIR_STRIP_EDGE.x) / (HAIR_STRIP_EDGE.y - HAIR_STRIP_EDGE.x), 0.0, 1.0);
}

bool hair_clipped(Material p_m, float p_alpha, float p_noise, uint p_layer) {
    const float noise = fract(p_noise + float((p_layer ^ (p_layer >> 7u)) & 1023u) * 0.61803399);
    return hair_coverage(p_m, p_alpha) < noise * HAIR_DITHER_RANGE + HAIR_DITHER_BIAS;
}

#endif
