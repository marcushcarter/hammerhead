#ifndef HAIR_GLSL
#define HAIR_GLSL

#include "common/material.glsl"

const float HAIR_STRAND_TILT = 0.35;

vec3 hair_tangent(vec2 p_flow, float p_strand, vec3 p_n, vec3 p_t, vec3 p_b) {
    const vec3 along = p_t * p_flow.x + p_b * p_flow.y;
    const vec3 t = dot(along, along) > 1e-3 ? normalize(along) : p_b;
    return normalize(t + p_n * ((p_strand - 0.5) * HAIR_STRAND_TILT));
}

float hair_shade(Material p_m, vec2 strand_root) {
    const vec2 strength = unpackUnorm4x8(p_m.model_params).xy;
    const vec2 shade = mix(vec2(1.0), vec2(0.45, 0.55) + vec2(1.15, 0.75) * strand_root, strength);
    return shade.x * shade.y;
}

#endif
