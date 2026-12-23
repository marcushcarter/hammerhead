#ifndef EYE_GLSL
#define EYE_GLSL

#include "common/gbuffer.glsl"
#include "common/material.glsl"
#include "common/color.glsl"
#include "common/shading_models.glsl"

const float EYE_ETA = 1.0 / 1.336;
const float EYE_TEXTURE_PUPIL = 0.28;
const float EYE_LIMBUS_IN = 0.92;
const float EYE_LIMBUS_OUT = 1.04;
const float EYE_REFRACT_COS_MIN = 0.2;
const float EYE_SLOPE_MAX = 0.98;
const float EYE_LIMBUS_DARKEN = 0.55;
const vec3 EYE_SCLERA_COLOR = vec3(0.74, 0.70, 0.68);
const vec3 EYE_CORNER_COLOR = vec3(0.95, 0.72, 0.68);

struct EyeFrame {
    vec3 axis;
    vec3 t;
    vec3 b;
    vec2 d;
    float r;
};

struct EyeSurface {
    vec3 albedo;
    float roughness;
    float ao;
    uint custom;
};

EyeFrame eye_frame(vec2 p_d, vec3 p_n, vec3 p_t, vec3 p_b) {
    EyeFrame f;
    f.d = p_d;
    f.r = length(p_d);
    f.axis = p_n;
    f.t = vec3(0.0);
    f.b = vec3(0.0);
    const vec3 projected = p_t - p_n * dot(p_n, p_t);
    if (!(dot(projected, projected) > 1e-20)) return f;
    const vec3 t = normalize(projected);
    const vec3 c = cross(p_n, t);
    const vec3 b = dot(c, p_b) < 0.0 ? -c : c;
    const vec3 radial = f.r > 1e-4 ? (t * p_d.x + b * p_d.y) / f.r : vec3(0.0);
    const float slope = min(EYE_IRIS_SLOPE * f.r, EYE_SLOPE_MAX);
    f.axis = normalize(p_n * sqrt(1.0 - slope * slope) - radial * slope);
    f.t = normalize(t - f.axis * dot(f.axis, t));
    const vec3 fc = cross(f.axis, f.t);
    f.b = dot(fc, p_b) < 0.0 ? -fc : fc;
    return f;
}

vec2 eye_refract(EyeFrame p_f, float p_depth, vec3 p_view, vec3 p_n) {
    const vec3 ray = refract(p_view, p_n, EYE_ETA);
    return p_f.d + vec2(dot(ray, p_f.t), dot(ray, p_f.b)) * (p_depth * (1.0 - p_f.r * p_f.r) / max(-dot(ray, p_f.axis), EYE_REFRACT_COS_MIN));
}

vec3 eye_sclera(Material p_m, vec4 p_extra, vec2 p_d, vec2 p_uv, vec2 p_dx, vec2 p_dy) {
    vec3 sclera = p_m.base_tex != TEXTURE_NONE ? sample_grad(p_m.base_tex, p_uv, p_dx, p_dy).rgb : vec3(1.0);
    sclera = mix(sclera, EYE_SCLERA_COLOR, p_extra.z);
    sclera *= mix(vec3(1.0), EYE_CORNER_COLOR, smoothstep(0.55, 1.0, abs(p_d.x) * EYE_IRIS_SLOPE) * p_extra.w);
    return sclera * srgb_to_linear(unpackUnorm4x8(p_m.color).rgb);
}

vec3 eye_iris(Material p_m, vec4 p_params, EyeFrame p_f, vec2 p_center, float p_radius, vec2 p_dx, vec2 p_dy, vec3 p_view, vec3 p_n) {
    const float pupil = clamp(p_params.z, 0.05, 0.95);
    vec2 e = p_f.r < 1.0 && dot(p_f.t, p_f.t) > 0.0 ? eye_refract(p_f, p_params.y, p_view, p_n) : p_f.d;
    const float len = min(length(e), EYE_LIMBUS_OUT);
    e = normalize(e + vec2(1e-6, 0.0));
    vec3 iris = srgb_to_linear(unpackUnorm4x8(p_m.model_color).rgb);
    if (p_m.base_tex != TEXTURE_NONE) {
        const float source = len < pupil ? len / pupil * EYE_TEXTURE_PUPIL : (len < 1.0 ? mix(EYE_TEXTURE_PUPIL, 1.0, (len - pupil) / (1.0 - pupil)) : len);
        iris *= sample_grad(p_m.base_tex, p_center + e * (source * p_radius), p_dx, p_dy).rgb;
    } else {
        const float a = atan(e.y, e.x);
        const float fibers = sin(a * 41.0 + 3.0 * sin(a * 7.0 + len * 4.0)) * sin(a * 67.0 + 2.0 * sin(a * 13.0));
        iris *= (1.0 + 0.35 * fibers) * mix(1.25, 0.8, smoothstep(pupil, 1.0, len));
    }
    iris *= 1.0 - EYE_LIMBUS_DARKEN * smoothstep(0.8, 1.0, len);
    return iris * smoothstep(pupil * 0.88, pupil * 1.08, len);
}

EyeSurface eye_surface(Material p_m, vec2 p_uv, vec2 p_dx, vec2 p_dy, vec3 p_view, vec3 p_n, vec3 p_t, vec3 p_b) {
    const vec2 center = unpackUnorm2x16(p_m.model_data);
    const vec4 params = unpackUnorm4x8(p_m.model_params);
    const vec4 extra = unpackUnorm4x8(p_m.model_extra);
    const float radius = max(params.x, 1.0 / 255.0);
    const EyeFrame f = eye_frame((p_uv - center) / radius, p_n, p_t, p_b);
    const float sclera = smoothstep(EYE_LIMBUS_IN, EYE_LIMBUS_OUT, f.r);
    EyeSurface s;
    s.albedo = vec3(0.0);
    if (sclera > 0.0) s.albedo += eye_sclera(p_m, extra, f.d, p_uv, p_dx, p_dy) * sclera;
    if (sclera < 1.0) s.albedo += eye_iris(p_m, params, f, center, radius, p_dx, p_dy, p_view, p_n) * (1.0 - sclera);
    s.roughness = mix(params.w, material_roughness(p_m), sclera);
    const float up = -f.d.y * EYE_IRIS_SLOPE;
    s.ao = mix(1.0, mix(0.38, 1.0, 1.0 - smoothstep(0.12, 0.62, up)) * mix(0.65, 1.0, smoothstep(-0.75, -0.2, up)), extra.y);
    s.custom = gbuffer_pack_custom(f.axis, f.r / GB_EYE_RADIUS_MAX);
    return s;
}

#endif
