#ifndef SKIN_GLSL
#define SKIN_GLSL

#include "common/constants.glsl"

const float SKIN_F0 = 0.028;
const float SKIN_OIL_ROUGHNESS = 0.61;
const float SKIN_OIL_MIX = 0.28;
const float SKIN_FUZZ = 0.05;
const float SKIN_DIFFUSE_NORMAL = 0.5;
const vec3 SKIN_ABSORPTION = vec3(210.0, 820.0, 1500.0);
const vec3 SKIN_TRANSMIT_COLOR = vec3(1.0, 0.45, 0.3);
const float SKIN_TRANSMIT_SCALE = 0.3;
const float SKIN_TRANSMIT_THICKNESS = 0.0012;
const float SKIN_SCATTER_RADIUS_MAX = 0.020;
const vec3 SKIN_PROFILE_NARROW = vec3(0.11, 0.08, 0.065);
const vec3 SKIN_PROFILE_WIDE = vec3(0.30, 0.23, 0.18);
const vec3 SKIN_MEAN_PATH = vec3(0.092, 0.070, 0.058);
const float SKIN_PLAIN_OIL = 0.283;
const vec4 SKIN_PLAIN = vec4(SKIN_PLAIN_OIL, 0.5, 0.5, 0.5);
const float SKIN_DRY = 1.20;
const float SKIN_OILY = 0.50;
const vec3 SKIN_MELANIN = vec3(0.75, 1.30, 1.95);
const vec3 SKIN_BLOOD = vec3(0.08, 0.72, 0.58);
const float SKIN_ALBEDO_MAX = 0.92;
const float SKIN_PROFILE_NARROW_SHARE = 0.75;
const float SKIN_PROFILE_WIDE_SHARE = 0.25;

float skin_fuzz(float p_n_dot_v) {
    const float grazing = 1.0 - clamp(p_n_dot_v, 0.0, 1.0);
    const float grazing2 = grazing * grazing;
    return grazing2 * grazing2 * SKIN_FUZZ;
}

vec4 skin_map(vec4 p_map, uint p_params) { return mix(SKIN_PLAIN, p_map, unpackUnorm4x8(p_params).w); }

vec3 skin_pigment(vec3 p_albedo, vec4 p_map, uint p_params) {
    const vec4 params = unpackUnorm4x8(p_params) * 2.0 - 1.0;
    const float melanin = params.y + p_map.b * 2.0 - 1.0;
    const float blood = params.z + p_map.g * 2.0 - 1.0;
    return min(p_albedo * exp(-SKIN_MELANIN * melanin - SKIN_BLOOD * blood), vec3(max(SKIN_ALBEDO_MAX, max(p_albedo.r, max(p_albedo.g, p_albedo.b)))));
}

float skin_shine(vec4 p_map, uint p_params) {
    const float oil = clamp(p_map.r * unpackUnorm4x8(p_params).x * 2.0, 0.0, 1.0);
    return mix(SKIN_DRY, SKIN_OILY, oil);
}

float skin_scatter(vec4 p_map) { return mix(0.75, 1.25, p_map.g); }

vec3 skin_bessel(vec3 p_z) { return exp(-p_z) * 0.5 * log(1.0 + 7.6 / p_z + 1.261 / (p_z * p_z)); }

vec3 skin_profile(float p_x) {
    const vec3 z = max(p_x, 1e-3) / SKIN_MEAN_PATH;
    return (skin_bessel(z) + skin_bessel(z * (1.0 / 3.0))) / SKIN_MEAN_PATH;
}

vec3 skin_profile_center(float p_half) {
    const vec3 z = p_half / SKIN_MEAN_PATH;
    return 2.0 * z * (2.0 + log(1.123 / z) + log(3.369 / z));
}

vec3 skin_transmit(float p_thickness, float p_axis_dot_l, float p_translucency) {
    const float back = clamp(0.1 - 0.8 * p_axis_dot_l, 0.0, 1.0) * p_translucency;
    return SKIN_TRANSMIT_COLOR * exp(-(p_thickness + SKIN_TRANSMIT_THICKNESS) * SKIN_ABSORPTION) * (back * SKIN_TRANSMIT_SCALE / PI);
}

#endif
