#ifndef SKY_GLSL
#define SKY_GLSL

#include "common/direct_light.glsl"

layout(set = 0, binding = 0) uniform texture2D u_sky_textures[];
layout(set = 0, binding = 2) uniform sampler u_sky_samplers[];

#ifndef SKY_STUDIO
#define SKY_STUDIO(p_light) ((p_light).studio != 0u)
#endif

const float SKY_PI = 3.14159265359;
const vec3 SKY_ZENITH = vec3(0.25, 0.45, 0.85);
const vec3 SKY_HORIZON = vec3(0.7, 0.8, 0.95);
const vec3 SKY_GROUND = vec3(0.12);
const float SKY_GRADIENT_STRENGTH = 0.35;
const float STUDIO_SPECULAR_MIPS = 6.0;
const uint STUDIO_GRAY = 2u;

float sky_sun_scale(vec3 p_illuminance) {
    return max(max(p_illuminance.r, max(p_illuminance.g, p_illuminance.b)), 1e-6) / SKY_PI;
}

vec3 sky_gradient(vec3 p_dir) {
    if (p_dir.y < 0.0) return SKY_GROUND;
    return mix(SKY_HORIZON, SKY_ZENITH, sqrt(clamp(p_dir.y, 0.0, 1.0)));
}

vec2 studio_oct_encode(vec3 p_dir) {
    const vec3 n = p_dir / (abs(p_dir.x) + abs(p_dir.y) + abs(p_dir.z));
    vec2 p = n.xz;
    if (n.y < 0.0) p = (1.0 - abs(n.zx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.z >= 0.0 ? 1.0 : -1.0);
    return p * 0.5 + 0.5;
}

vec3 studio_sample(DirectLightBuffer p_light, uint p_texture, vec3 p_dir, float p_lod) {
    return textureLod(sampler2D(u_sky_textures[nonuniformEXT(p_texture)], u_sky_samplers[nonuniformEXT(p_light.studio_sampler)]), studio_oct_encode(p_dir), p_lod).rgb * p_light.studio_fill;
}

vec3 studio_ambient(DirectLightBuffer p_light, vec3 p_n) {
    const float basis[9] = float[9](1.0, p_n.y, p_n.z, p_n.x, p_n.x * p_n.y, p_n.y * p_n.z, 3.0 * p_n.z * p_n.z - 1.0, p_n.x * p_n.z, p_n.x * p_n.x - p_n.y * p_n.y);
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 9; i++) sum += p_light.studio_harmonics[i].rgb * basis[i];
    return max(sum, vec3(0.0));
}

vec3 sky_radiance(DirectLightBuffer p_light, vec3 p_dir) {
    if (SKY_STUDIO(p_light)) return p_light.studio == STUDIO_GRAY ? vec3(p_light.studio_fill) : studio_sample(p_light, p_light.studio_background, p_dir, 0.0);
    return sky_gradient(p_dir) * SKY_GRADIENT_STRENGTH * sky_sun_scale(p_light.illuminance);
}

vec3 sky_specular(DirectLightBuffer p_light, vec3 p_dir, float p_roughness) {
    if (SKY_STUDIO(p_light)) return p_light.studio == STUDIO_GRAY ? studio_ambient(p_light, p_dir) : studio_sample(p_light, p_light.studio_specular, p_dir, sqrt(clamp(p_roughness, 0.0, 1.0)) * (STUDIO_SPECULAR_MIPS - 1.0));
    return sky_radiance(p_light, p_dir);
}

vec3 sky_ambient(DirectLightBuffer p_light, vec3 p_n) {
    if (SKY_STUDIO(p_light)) return studio_ambient(p_light, p_n);
    return mix(SKY_GROUND, SKY_ZENITH, p_n.y * 0.5 + 0.5) * SKY_GRADIENT_STRENGTH * sky_sun_scale(p_light.illuminance);
}

#endif
