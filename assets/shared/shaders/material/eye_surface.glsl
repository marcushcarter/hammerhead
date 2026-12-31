#ifndef EYE_SURFACE_GLSL
#define EYE_SURFACE_GLSL

#include "common/constants.glsl"
#include "common/gbuffer.glsl"
#include "material/material.glsl"
#include "common/color.glsl"
#include "lighting/shading_models.glsl"

const float EYE_TEXTURE_PUPIL = 0.28;
const float EYE_SIZE_MAX = 1.275;
const float EYE_BLEND_WIDTH = 0.24;
const float EYE_BLEND_FIBER = 0.45;
const float EYE_FIBER_STEP = 0.022;
const float EYE_FIBER_RELIEF = 2.2;
const float EYE_RIPPLE = 0.075;
const float EYE_BULGE = 0.085;
const vec3 EYE_INNER_TINT = vec3(1.18, 1.0, 0.80);
const vec3 EYE_PUPIL_RIM = vec3(0.42, 0.26, 0.18);
const vec3 EYE_SCLERA_COLOR = vec3(0.74, 0.70, 0.68);
const vec3 EYE_CORNER_COLOR = vec3(0.95, 0.72, 0.68);
const vec3 EYE_SCLERA_EDGE = vec3(0.70, 0.77, 0.84);
const vec3 EYE_SCLERA_TONE = vec3(0.70, 0.645, 0.62);
const float EYE_SCLERA_FALL = 0.72;
const float EYE_IRIS_CHROMA = 0.82;
const float EYE_IRIS_TONE = 0.80;

struct EyeTriangle {
    vec2 d0;
    vec2 d1;
    vec2 d2;
    vec3 e1;
    vec3 e2;
};

struct EyeFrame {
    vec3 axis;
    vec3 t;
    vec3 b;
    vec3 n;
    vec2 d;
    float r;
};

struct EyeSurface {
    vec3 albedo;
    vec3 normal;
    float roughness;
    float ao;
    float fiber;
    uint custom;
};

vec3 eye_point(vec2 p_d, float p_bulge) {
    const vec2 side = p_d * EYE_IRIS_SLOPE;
    const float r2 = dot(p_d, p_d);
    const float s2 = dot(side, side);
    const vec3 dir = s2 < 1.0 ? vec3(side, sqrt(1.0 - s2)) : vec3(side * ((2.0 - sqrt(s2)) / sqrt(s2)), -sqrt(max(1.0 - (2.0 - sqrt(s2)) * (2.0 - sqrt(s2)), 0.0)));
    return dir * (1.0 + EYE_BULGE * p_bulge * max(1.0 - r2, 0.0));
}

EyeFrame eye_frame(EyeTriangle p_tri, vec2 p_d, vec3 p_n, float p_bulge) {
    EyeFrame f;
    f.d = p_d;
    f.r = length(p_d);
    f.axis = p_n;
    f.n = p_n;
    f.t = vec3(0.0);
    f.b = vec3(0.0);
    const vec2 d1 = p_tri.d1 - p_tri.d0;
    const vec2 d2 = p_tri.d2 - p_tri.d0;
    const float side = d1.x * d2.y - d2.x * d1.y < 0.0 ? -1.0 : 1.0;
    const vec3 world_t = (p_tri.e1 * d2.y - p_tri.e2 * d1.y) * side;
    const vec3 world_b = (p_tri.e2 * d1.x - p_tri.e1 * d2.x) * side;
    const vec3 origin = eye_point(p_tri.d0, p_bulge);
    const vec3 local_t = ((eye_point(p_tri.d1, p_bulge) - origin) * d2.y - (eye_point(p_tri.d2, p_bulge) - origin) * d1.y) * side;
    const float round_slope = min(EYE_IRIS_SLOPE * f.r, EYE_SLOPE_MAX);
    const float cornea = eye_slope(f.r);
    const float slope = mix(round_slope, cornea, p_bulge);
    const vec3 local_n = vec3(p_d * (slope / max(f.r, 1e-4)), sqrt(1.0 - slope * slope));
    const vec3 world_m = world_t - p_n * dot(p_n, world_t);
    const vec3 local_m = local_t - local_n * dot(local_n, local_t);
    if (!(dot(world_m, world_m) > 1e-20) || !(dot(local_m, local_m) > 1e-20)) return f;
    const vec3 m = normalize(world_m);
    const vec3 k = cross(p_n, m) * (dot(cross(world_t, world_b), p_n) < 0.0 ? -1.0 : 1.0);
    const vec3 lm = normalize(local_m);
    const vec3 lk = cross(local_n, lm);
    f.t = p_n * local_n.x + m * lm.x + k * lk.x;
    f.b = p_n * local_n.y + m * lm.y + k * lk.y;
    f.axis = p_n * local_n.z + m * lm.z + k * lk.z;
    if (cornea > round_slope) f.n = normalize(f.axis * sqrt(1.0 - cornea * cornea) + (f.t * p_d.x + f.b * p_d.y) * (cornea / max(f.r, 1e-4)));
    return f;
}

vec2 eye_refract(EyeFrame p_f, float p_depth, vec3 p_view) {
    const vec3 ray = refract(p_view, p_f.n, EYE_ETA);
    return p_f.d + vec2(dot(ray, p_f.t), dot(ray, p_f.b)) * (eye_depth(p_depth, min(p_f.r, 1.0)) / max(-dot(ray, p_f.axis), EYE_REFRACT_COS_MIN));
}

vec3 eye_sclera(Material p_m, vec4 p_extra, vec2 p_d, float p_r, vec2 p_uv, vec2 p_dx, vec2 p_dy) {
    vec3 sclera = p_m.base_tex != TEXTURE_NONE ? sample_grad(p_m.base_tex, p_uv, p_dx, p_dy).rgb : vec3(1.0);
    sclera = mix(sclera, EYE_SCLERA_COLOR, p_extra.z);
    sclera *= mix(vec3(1.0), EYE_CORNER_COLOR, smoothstep(0.55, 1.0, abs(p_d.x) * EYE_IRIS_SLOPE) * p_extra.w);
    sclera *= mix(EYE_SCLERA_EDGE, vec3(1.0), smoothstep(0.95, 1.35, p_r));
    sclera *= EYE_SCLERA_TONE * mix(1.0, EYE_SCLERA_FALL, smoothstep(1.2, 2.0, p_r));
    return sclera * srgb_to_linear(unpackUnorm4x8(p_m.color).rgb);
}

vec2 eye_ripple(vec2 p_d, float p_wet) {
    const vec2 q = p_d * mix(1.35, 0.8, p_wet);
    const vec2 a = vec2(cos(7.1 * q.x + 2.3 * sin(4.7 * q.y)), cos(8.3 * q.y + 2.1 * sin(5.9 * q.x) + 0.9));
    const vec2 b = vec2(cos(13.7 * q.y + 3.1 * q.x + 1.7), cos(15.1 * q.x - 4.3 * q.y));
    return (a + 0.6 * b) * (EYE_RIPPLE * p_wet);
}

vec3 eye_iris(Material p_m, vec4 p_params, vec4 p_look, EyeFrame p_f, vec2 p_center, float p_radius, vec2 p_dx, vec2 p_dy, vec3 p_view, out float r_fiber) {
    r_fiber = 0.0;
    vec2 e = p_f.r < GB_EYE_LIMBUS_OUT && dot(p_f.t, p_f.t) > 0.0 ? eye_refract(p_f, p_params.y, p_view) : p_f.d;
    const float len = min(length(e), 1.0);
    e = normalize(e + vec2(1e-6, 0.0));
    const float ragged = 1.0 + 0.016 * sin(3.0 * atan(e.y, e.x) + 1.1) + 0.011 * sin(8.0 * atan(e.y, e.x) + 0.4) + 0.006 * sin(19.0 * atan(e.y, e.x));
    const float pupil = clamp(p_params.z * ragged, 0.05, 0.95);
    vec3 iris = vec3(1.0);
    float tone = 0.6;
    if (p_m.base_tex != TEXTURE_NONE) {
        const float source = (len < pupil ? len / pupil * EYE_TEXTURE_PUPIL : mix(EYE_TEXTURE_PUPIL, 0.97, (len - pupil) / (1.0 - pupil))) * p_radius;
        const vec3 fibers = sample_grad(p_m.base_tex, p_center + e * source, p_dx, p_dy).rgb;
        const float beside = sample_grad(p_m.base_tex, p_center + normalize(e + vec2(-e.y, e.x) * EYE_FIBER_STEP) * source, p_dx, p_dy).g;
        const float side = dot(cross(p_f.axis, p_f.t), p_f.b) < 0.0 ? -1.0 : 1.0;
        r_fiber = side * clamp((beside - fibers.g) / (beside + fibers.g + 0.05) * EYE_FIBER_RELIEF, -1.0, 1.0) * smoothstep(pupil, pupil + 0.1, len);
        iris *= fibers;
        tone = fibers.g;
    } else {
        const float a = atan(e.y, e.x);
        const float fibers = sin(a * 41.0 + 3.0 * sin(a * 7.0 + len * 4.0)) * sin(a * 67.0 + 2.0 * sin(a * 13.0));
        iris *= (1.0 + 0.35 * fibers) * mix(1.25, 0.8, smoothstep(pupil, 1.0, len));
    }
    const float across = (len - pupil) / (1.0 - pupil) + (tone - 0.6) * EYE_BLEND_FIBER;
    const float reach = mix(-0.5, 1.5, p_look.x);
    const float inner = 1.0 - smoothstep(reach - EYE_BLEND_WIDTH, reach + EYE_BLEND_WIDTH, across);
    iris *= mix(srgb_to_linear(unpackUnorm4x8(p_m.model_color).rgb), srgb_to_linear(unpackUnorm4x8(p_m.skin_tex).rgb), inner);
    iris *= mix(EYE_INNER_TINT, vec3(1.0), smoothstep(pupil, pupil + 0.3, len));
    iris *= mix(EYE_PUPIL_RIM, vec3(1.0), smoothstep(pupil, pupil + 0.07, len));
    iris *= 1.0 - p_look.y * smoothstep(0.98 - 0.45 * p_look.z, 1.0, len);
    iris = max(mix(vec3(dot(iris, LUMA)), iris, EYE_IRIS_CHROMA), vec3(0.0)) * EYE_IRIS_TONE;
    return iris * smoothstep(pupil * 0.93, pupil * 1.05, len);
}

EyeSurface eye_surface(Material p_m, EyeTriangle p_tri, vec2 p_uv, vec2 p_dx, vec2 p_dy, vec3 p_view, vec3 p_n) {
    const vec2 center = unpackUnorm2x16(p_m.model_data);
    const vec4 params = unpackUnorm4x8(p_m.model_params);
    const vec4 extra = unpackUnorm4x8(p_m.model_extra);
    const vec4 look = unpackUnorm4x8(p_m.skin_params);
    const float texture_radius = max(params.x, 1.0 / 255.0);
    const float size = max(look.w * EYE_SIZE_MAX, 0.1);
    const float radius = texture_radius * size;
    const EyeTriangle tri = EyeTriangle((p_tri.d0 - center) / radius, (p_tri.d1 - center) / radius, (p_tri.d2 - center) / radius, p_tri.e1, p_tri.e2);
    const EyeFrame f = eye_frame(tri, (p_uv - center) / radius, p_n, material_metallic(p_m));
    const float iris = gbuffer_eye_iris(f.r);
    EyeSurface s;
    s.albedo = vec3(0.0);
    s.fiber = 0.0;
    const float covered = f.r * size;
    const vec2 white_uv = size < 0.998 && covered < 1.08 ? center + (p_uv - center) * (1.08 / max(covered, 1e-3)) : p_uv;
    if (iris < 1.0) s.albedo += eye_sclera(p_m, extra, f.d, f.r, white_uv, p_dx, p_dy) * (1.0 - iris);
    if (iris > 0.0) s.albedo += eye_iris(p_m, params, look, f, center, texture_radius, p_dx, p_dy, p_view, s.fiber) * iris;
    s.normal = f.n;
    const float wet = unpackUnorm4x8(p_m.model_color).a;
    const float ripple = smoothstep(1.0, 1.35, f.r) * (1.0 - smoothstep(0.06, 0.25, (length(p_dx) + length(p_dy)) / radius));
    if (wet * ripple > 0.0) {
        const vec2 g = eye_ripple(f.d, wet) * ripple;
        s.normal = normalize(f.n - f.t * g.x - f.b * g.y);
    }
    s.roughness = mix(material_roughness(p_m), params.w, iris);
    const float up = -f.d.y * EYE_IRIS_SLOPE;
    s.ao = mix(1.0, mix(0.38, 1.0, 1.0 - smoothstep(0.12, 0.62, up)) * mix(0.65, 1.0, smoothstep(-0.75, -0.2, up)), extra.y);
    s.custom = gbuffer_pack_custom(f.axis, f.r / GB_EYE_RADIUS_MAX);
    return s;
}

#endif
