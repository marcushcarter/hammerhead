#ifndef HAIR_GLSL
#define HAIR_GLSL

#include "common/constants.glsl"

const float HAIR_SPECULAR_MAX = 2.0;
const float HAIR_F0 = 0.0465;
const float HAIR_SCALE_TILT = 0.035;
const float HAIR_ROUGHNESS_SCALE = 0.6;
const float HAIR_ROUGHNESS_MIN = 0.12;
const float HAIR_SHINE = 0.3;
const float HAIR_EXTINCTION = 130.0;
const float HAIR_MULTIPLE = 1.425;
const float HAIR_FILL = 2.775;
const float HAIR_REFLECTION_ROUGHNESS = 0.4;
const float HAIR_COLOR_MIN = 0.0015;
const float HAIR_COLOR_MAX = 0.95;

float hair_lobe(float p_width, float p_x) { return exp(-0.5 * p_x * p_x / (p_width * p_width)) / (2.5066 * p_width); }

float hair_fresnel(float p_cos) {
    const float k = 1.0 - clamp(p_cos, 0.0, 1.0);
    const float k2 = k * k;
    return HAIR_F0 + (1.0 - HAIR_F0) * k2 * k2 * k;
}

vec3 hair_color(vec3 p_albedo) { return clamp(p_albedo, vec3(HAIR_COLOR_MIN), vec3(HAIR_COLOR_MAX)); }

vec3 hair_absorption(vec3 p_color) { return 1.0 - pow(p_color, vec3(0.32)); }

vec3 hair_extinction(vec3 p_color) { return HAIR_EXTINCTION * (0.35 + 1.1 * hair_absorption(p_color)); }

vec3 hair_tint(vec3 p_color) { return p_color / max(dot(p_color, LUMA), 1e-3); }

float hair_roughness(float p_roughness, float p_strand) { return max(p_roughness * HAIR_ROUGHNESS_SCALE, HAIR_ROUGHNESS_MIN) * mix(0.85, 1.2, fract(p_strand * 17.3)); }

float hair_shine(float p_specular) { return p_specular * HAIR_SPECULAR_MAX * HAIR_SHINE; }

vec3 hair_facing(vec3 p_t, vec3 p_v) { return normalize(p_v - p_t * dot(p_v, p_t) + 1e-5); }

vec3 hair_fibre(vec3 p_t, vec3 p_v, vec3 p_l, vec3 p_color, float p_roughness, float p_shine, float p_backlight) {
    const float v_dot_l = dot(p_v, p_l);
    const float sin_l = clamp(dot(p_t, p_l), -1.0, 1.0);
    const float sin_v = clamp(dot(p_t, p_v), -1.0, 1.0);
    const float cos_l = sqrt(1.0 - sin_l * sin_l);
    const float cos_v = sqrt(1.0 - sin_v * sin_v);
    const float cos_d = max(sqrt(clamp(0.5 + 0.5 * (cos_l * cos_v + sin_l * sin_v), 0.0, 1.0)), 0.1);
    const vec3 lp = p_l - sin_l * p_t;
    const vec3 vp = p_v - sin_v * p_t;
    const float cos_phi = dot(lp, vp) * inversesqrt(dot(lp, lp) * dot(vp, vp) + 1e-4);
    const float cos_half = sqrt(clamp(0.5 + 0.5 * cos_phi, 0.0, 1.0));
    const float width = p_roughness * p_roughness;
    const float along = sin_l + sin_v;

    const float sin_tilt = sin(-2.0 * HAIR_SCALE_TILT);
    const float cos_tilt = cos(-2.0 * HAIR_SCALE_TILT);
    const float surface_shift = 2.0 * sin_tilt * (cos_tilt * cos_half * cos_v + sin_tilt * sin_v);
    const float surface = hair_lobe(width * 1.414 * max(cos_half, 0.2), along - surface_shift) * 0.25 * cos_half * hair_fresnel(sqrt(clamp(0.5 + 0.5 * v_dot_l, 0.0, 1.0)));

    const float bend = 1.0 / (1.19 / cos_d + 0.36 * cos_d);
    const float h = cos_half * (1.0 + bend * (0.6 - 0.8 * cos_phi));
    const float enter = 1.0 - hair_fresnel(cos_d * sqrt(clamp(1.0 - h * h, 0.0, 1.0)));
    const vec3 through_color = pow(p_color, vec3(0.5 * sqrt(max(1.0 - h * h * bend * bend, 0.0)) / cos_d));
    const vec3 through = hair_lobe(width * 0.5 + 0.02, along - HAIR_SCALE_TILT) * enter * enter * exp(-3.65 * cos_phi - 3.98) * through_color;

    const float inside = hair_fresnel(cos_d * 0.5);
    const vec3 bounce_color = pow(p_color, vec3(0.55 / cos_d));
    const vec3 bounce = hair_lobe(width * 2.0, along - 4.0 * HAIR_SCALE_TILT) * (1.0 - inside) * (1.0 - inside) * inside * exp(17.0 * cos_phi - 16.78) * bounce_color;

    return vec3(surface * p_shine) + through * p_backlight + bounce * (4.0 * p_shine);
}

vec3 hair_multiple(vec3 p_n, vec3 p_t, vec3 p_facing, vec3 p_l, vec3 p_color, vec3 p_light) {
    const float wrap = clamp((dot(normalize(p_facing * 0.6 + p_n), p_l) + 0.6) / 2.2, 0.0, 1.0);
    return p_color * pow(hair_tint(p_color), 0.3 * (1.0 - p_light)) * p_light * (mix(wrap, 1.0 - abs(dot(p_t, p_l)), 0.35) * HAIR_MULTIPLE / PI);
}

vec3 hair_reflection(vec3 p_color, float p_shine) { return (0.012 + 0.16 * sqrt(p_color * hair_tint(p_color) + 1e-8)) * p_shine; }

#endif
