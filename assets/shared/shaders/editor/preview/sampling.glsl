#ifndef SAMPLING_GLSL
#define SAMPLING_GLSL

#include "common/constants.glsl"

float luma(vec3 p_c) { return dot(p_c, LUMA); }

void basis(vec3 p_n, out vec3 r_t, out vec3 r_b) {
    r_t = normalize(cross(abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), p_n));
    r_b = cross(p_n, r_t);
}

vec3 sample_cosine(vec3 p_n, vec2 p_u) {
    const float r = sqrt(p_u.x);
    const float a = 2.0 * PI * p_u.y;
    vec3 t, b;
    basis(p_n, t, b);
    return normalize(t * (r * cos(a)) + b * (r * sin(a)) + p_n * sqrt(max(1.0 - p_u.x, 1e-6)));
}

vec3 sample_hemisphere(vec3 p_n, vec2 p_u) {
    const float r = sqrt(max(1.0 - p_u.x * p_u.x, 0.0));
    const float a = 2.0 * PI * p_u.y;
    vec3 t, b;
    basis(p_n, t, b);
    return normalize(t * (r * cos(a)) + b * (r * sin(a)) + p_n * max(p_u.x, 1e-4));
}

#endif
