#ifndef SHADING_MODELS_GLSL
#define SHADING_MODELS_GLSL

#include "common/brdf.glsl"

const float EYE_F0 = 0.03;
const float EYE_AXIS_BLEND = 0.3;
const float EYE_WRAP = 0.15;
const float EYE_SUN_ROUGHNESS = 0.05;
const float EYE_IRIS_SLOPE = 0.45;
const float HAIR_SPECULAR_MAX = 2.0;
const float HAIR_WIDTH_MIN = 0.35;
const float HAIR_SHIFT = 0.22;
const float HAIR_REFLECTION_ROUGHNESS = 0.84;
const float SKIN_F0 = 0.028;
const float SKIN_OIL_ROUGHNESS = 0.61;
const float SKIN_OIL_MIX = 0.28;
const float SKIN_FUZZ = 0.05;
const float SKIN_DIFFUSE_NORMAL = 0.5;
const vec3 SKIN_ABSORPTION = vec3(210.0, 820.0, 1500.0);
const vec3 SKIN_TRANSMIT_COLOR = vec3(1.0, 0.45, 0.3);
const float SKIN_TRANSMIT_SCALE = 0.8;
const float SKIN_TRANSMIT_THICKNESS = 0.0012;
const float SKIN_SCATTER_RADIUS_MAX = 0.020;
const vec3 SKIN_PROFILE_NARROW = vec3(0.24, 0.115, 0.07);
const vec3 SKIN_PROFILE_WIDE = vec3(0.42, 0.19, 0.10);
const float SKIN_PROFILE_NARROW_SHARE = 0.75;
const float SKIN_PROFILE_WIDE_SHARE = 0.25;
const float FOLIAGE_WRAP = 0.5;
const float FOLIAGE_FORWARD = 2.0;

float hair_lobe(float p_t_dot_lv, float p_shift, float p_width) {
    const float x = (p_t_dot_lv - p_shift) / p_width;
    return exp(-0.5 * x * x);
}

float hair_width(float p_roughness) { return max(p_roughness * 2.0, HAIR_WIDTH_MIN); }

float hair_strength(float p_specular, float p_strand) { return p_specular * HAIR_SPECULAR_MAX * (0.5 + 0.8 * p_strand); }

float hair_diffuse(float p_n_dot_l) { return 1.05 / BRDF_PI * clamp(p_n_dot_l * 0.6 + 0.4, 0.0, 1.0); }

float hair_back(float p_v_dot_l, float p_backlight) {
    const float behind = clamp(0.5 - 0.5 * p_v_dot_l, 0.0, 1.0);
    const float behind2 = behind * behind;
    return behind2 * behind2 * behind2 * p_backlight;
}

vec3 hair_direct(vec3 p_tint, float p_along, float p_n_dot_l, float p_shift, float p_width, float p_strength, float p_back) {
    const vec3 lobes = (0.05 * hair_lobe(p_along, p_shift - 0.08, 0.13 * p_width) + 0.17 * p_tint * hair_lobe(p_along, p_shift + 0.13, 0.24 * p_width)) / p_width;
    return lobes * (p_strength * clamp(p_n_dot_l + 0.25, 0.0, 1.0)) + p_tint * (0.1 * p_back * clamp(p_n_dot_l + 0.4, 0.0, 1.0));
}

vec3 hair_reflection(vec3 p_tint, float p_strand, float p_strength) { return (0.035 + 0.12 * p_tint) * ((0.4 + p_strand) * p_strength); }

float foliage_transmit(float p_n_dot_l, float p_v_dot_l) {
    const float wrap = clamp((FOLIAGE_WRAP - p_n_dot_l) / ((1.0 + FOLIAGE_WRAP) * (1.0 + FOLIAGE_WRAP)), 0.0, 1.0);
    const float forward = clamp(-p_v_dot_l, 0.0, 1.0);
    const float forward2 = forward * forward;
    return wrap * (1.0 + FOLIAGE_FORWARD * forward2 * forward2) / BRDF_PI;
}

float eye_wrap_light(float p_axis_dot_l) { return clamp(p_axis_dot_l * (1.0 - EYE_WRAP) + EYE_WRAP, 0.0, 1.0); }

float eye_caustic(vec3 p_n, vec3 p_axis, vec3 p_l, float p_radius) {
    const vec3 radial = p_n - p_axis * dot(p_n, p_axis);
    const vec3 light_side = p_l - p_axis * dot(p_l, p_axis);
    const float across = clamp(-dot(radial * inversesqrt(max(dot(radial, radial), 1e-8)), light_side), 0.0, 1.0);
    return 1.1 * across * smoothstep(0.1, 0.45, p_radius * EYE_IRIS_SLOPE) * clamp(dot(p_axis, p_l) + 0.3, 0.0, 1.0);
}

float skin_fuzz(float p_n_dot_v) {
    const float grazing = 1.0 - clamp(p_n_dot_v, 0.0, 1.0);
    const float grazing2 = grazing * grazing;
    return grazing2 * grazing2 * SKIN_FUZZ;
}

vec3 skin_transmit(float p_thickness, float p_axis_dot_l, float p_translucency) {
    const float back = clamp(0.1 - 0.8 * p_axis_dot_l, 0.0, 1.0) * p_translucency;
    return SKIN_TRANSMIT_COLOR * exp(-(p_thickness + SKIN_TRANSMIT_THICKNESS) * SKIN_ABSORPTION) * (back * SKIN_TRANSMIT_SCALE / BRDF_PI);
}

#endif
