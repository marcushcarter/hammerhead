#ifndef SHADE_TYPES_GLSL
#define SHADE_TYPES_GLSL

#include "lighting/screen_light.glsl"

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
