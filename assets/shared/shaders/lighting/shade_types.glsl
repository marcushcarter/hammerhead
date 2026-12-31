#ifndef SHADE_TYPES_GLSL
#define SHADE_TYPES_GLSL

#include "gi/ssgi_common.glsl"

const float SSGI_UPSAMPLE_DEPTH_SIGMA = 0.02;
const float SSGI_UPSAMPLE_SETTLED = 0.1;

struct ScreenLight {
    vec3 near;
    float open;
};

ScreenLight screen_light(ivec2 p_pixel, float p_depth, vec3 p_n) {
    if (pc.ssgi_index == SS_NONE) return ScreenLight(vec3(0.0), 1.0);
    const ivec2 size = textureSize(u_textures[pc.ssgi_index], 0);
    const ivec2 base = p_pixel >> 1;
    const vec2 f = vec2(p_pixel & 1) * 0.5;
    const float inv_depth = -1.0 / (p_depth * SSGI_UPSAMPLE_DEPTH_SIGMA);
    vec4 sum = vec4(0.0);
    float weights = 0.0;
    for (int k = 0; k < 4; k++) {
        const ivec2 o = ivec2(k & 1, k >> 1);
        const vec2 b = mix(1.0 - f, f, vec2(o));
        if (b.x * b.y == 0.0 && weights > SSGI_UPSAMPLE_SETTLED) continue;
        const ivec2 q = min(base + o, size - 1);
        const uint guide = texelFetch(u_utextures[pc.ssgi_guide_index], q, 0).x;
        if (guide == 0u) continue;
        const float c = max(dot(ssgi_guide_normal(guide), p_n), 0.0);
        const float w = (b.x * b.y + 1e-3) * (exp(abs(ssgi_guide_depth(guide) - p_depth) * inv_depth) * c * c * c * c + 1e-4);
        sum += texelFetch(u_textures[pc.ssgi_index], q, 0) * w;
        weights += w;
    }
    if (weights <= 0.0) return ScreenLight(vec3(0.0), 1.0);
    sum /= weights;
    return ScreenLight(sum.rgb, sum.a);
}

struct ShadePoint {
    ivec2 pixel;
    vec3 world;
    float linear;
    vec3 v;
    vec3 n;
    vec3 body_n;
    vec3 axis;
    vec3 albedo;
    float ao;
    float roughness;
    float metallic;
    float model_value;
    float custom_value;
};

struct ShadeLight {
    vec3 l;
    vec3 rim_l;
    vec3 sun;
    float shadow;
    float visibility;
    vec3 rim;
    vec3 ambient;
    ScreenLight screen;
    vec3 mirror;
    vec3 reflection;
};

struct ShadeResult {
    vec3 radiance;
    vec3 irradiance;
    float scatter;
};

const float EYE_SOFTBOX_MIN = 0.02;
const float SOFTBOX_ALPHA = 0.45;

vec3 far_light(vec3 p_n) { return sky_ambient(pc.direct_light, p_n); }

float light_alpha() { return pc.direct_light.angular_radius > EYE_SOFTBOX_MIN ? pc.direct_light.angular_radius * SOFTBOX_ALPHA : pc.direct_light.angular_radius; }

#endif
