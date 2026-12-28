#ifndef SHADING_MODELS_GLSL
#define SHADING_MODELS_GLSL

#include "common/brdf.glsl"
#include "common/eye_light.glsl"

const float EYE_F0 = 0.0207;
const float EYE_ETA = 1.0 / 1.336;
const float EYE_DEPTH = 0.56;
const float EYE_REFRACT_COS_MIN = 0.2;
const float EYE_SLOPE_MAX = 0.98;
const float EYE_BOWL = 0.25;
const float EYE_SKY_OPEN = 0.6;
const float EYE_AXIS_BLEND = 0.3;
const vec3 EYE_WRAP = vec3(0.30, 0.18, 0.12);
const float EYE_IRIS_SLOPE = 0.45;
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
const float FOLIAGE_WRAP = 0.5;
const float FOLIAGE_FORWARD = 2.0;

float hair_lobe(float p_width, float p_x) { return exp(-0.5 * p_x * p_x / (p_width * p_width)) / (2.5066 * p_width); }

float hair_fresnel(float p_cos) {
    const float k = 1.0 - clamp(p_cos, 0.0, 1.0);
    const float k2 = k * k;
    return HAIR_F0 + (1.0 - HAIR_F0) * k2 * k2 * k;
}

vec3 hair_color(vec3 p_albedo) { return clamp(p_albedo, vec3(HAIR_COLOR_MIN), vec3(HAIR_COLOR_MAX)); }

vec3 hair_absorption(vec3 p_color) { return 1.0 - pow(p_color, vec3(0.32)); }

vec3 hair_extinction(vec3 p_color) { return HAIR_EXTINCTION * (0.35 + 1.1 * hair_absorption(p_color)); }

vec3 hair_tint(vec3 p_color) { return p_color / max(dot(p_color, vec3(0.2126, 0.7152, 0.0722)), 1e-3); }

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
    return p_color * pow(hair_tint(p_color), 0.3 * (1.0 - p_light)) * p_light * (mix(wrap, 1.0 - abs(dot(p_t, p_l)), 0.35) * HAIR_MULTIPLE / BRDF_PI);
}

vec3 hair_reflection(vec3 p_color, float p_shine) { return (0.012 + 0.16 * sqrt(p_color * hair_tint(p_color) + 1e-8)) * p_shine; }

float foliage_transmit(float p_n_dot_l, float p_v_dot_l) {
    const float wrap = clamp((FOLIAGE_WRAP - p_n_dot_l) / ((1.0 + FOLIAGE_WRAP) * (1.0 + FOLIAGE_WRAP)), 0.0, 1.0);
    const float forward = clamp(-p_v_dot_l, 0.0, 1.0);
    const float forward2 = forward * forward;
    return wrap * (1.0 + FOLIAGE_FORWARD * forward2 * forward2) / BRDF_PI;
}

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
    return SKIN_TRANSMIT_COLOR * exp(-(p_thickness + SKIN_TRANSMIT_THICKNESS) * SKIN_ABSORPTION) * (back * SKIN_TRANSMIT_SCALE / BRDF_PI);
}

#endif
