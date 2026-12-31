#ifndef SHADE_HAIR_GLSL
#define SHADE_HAIR_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"
#include "lighting/studio_shadow.glsl"
#include "lighting/shade_types.glsl"
#include "lighting/hair.glsl"

const float HAIR_SPREAD = 0.0035;
const float HAIR_RIM_SPREAD = 0.004;
const uint HAIR_TAPS = 10u;
const uint HAIR_TAPS_MIN = 4u;
const float HAIR_TAPS_FULL = 0.0012;
const uint HAIR_RIM_TAPS = 4u;

bool hair_through(uint p_cascade, vec3 p_world, vec3 p_extinction, float p_spread, uint p_taps, out vec3 r_light, out float r_edge) {
    r_light = vec3(1.0);
    r_edge = 1.0;
    const uint index = pc.shadows.index[p_cascade];
    const vec4 params = pc.direct_light.cascade_params[p_cascade];
    if (index == SUN_SHADOW_NONE || params.z == 0.0) return false;
    const vec3 s = (pc.direct_light.cascade_view_proj[p_cascade] * vec4(p_world, 1.0)).xyz;
    r_edge = max(abs(s.x), abs(s.y));
    if (r_edge >= 1.0 - SUN_SHADOW_MARGIN || s.z >= 1.0) return false;
    const ivec2 size = textureSize(u_textures[nonuniformEXT(index)], 0);
    const vec2 center = (s.xy * 0.5 + 0.5) * vec2(size);
    const float spread = max(p_spread * 0.5 * params.z * float(size.x), 1.0);
    const float ref = max(s.z, 0.0) - params.y;
    const float angle = 2.0 * PI * interleaved_noise(vec2(shade_pixel) + 5.588238 * float(pc.frame & 63u));
    vec3 sum = vec3(0.0);
    for (uint i = 0u; i < p_taps; i++) {
        const ivec2 t = clamp(ivec2(center + studio_disc(i, p_taps, angle) * spread), ivec2(0), size - 1);
        const float inside = max(ref - texelFetch(u_textures[nonuniformEXT(index)], t, 0).r, 0.0) / params.w;
        sum += exp(-inside * p_extinction);
    }
    r_light = sum / float(p_taps);
    return true;
}

vec3 hair_rim(vec3 p_world, vec3 p_extinction) {
    if (all(equal(uvec2(pc.shadows), uvec2(0u)))) return vec3(1.0);
    vec3 light;
    float edge;
    hair_through(SUN_DYNAMIC0, p_world, p_extinction, HAIR_RIM_SPREAD, HAIR_RIM_TAPS, light, edge);
    return light;
}

uint hair_taps(float p_distance) {
    const float pixel = p_distance * 2.0 * pc.camera.tan_half_fov_y / float(textureSize(u_textures[pc.normal_index], 0).y);
    return uint(clamp(float(HAIR_TAPS) * HAIR_TAPS_FULL / max(pixel, 1e-6), float(HAIR_TAPS_MIN), float(HAIR_TAPS)));
}

vec3 hair_sun(vec3 p_world, vec3 p_n, vec3 p_extinction, uint p_taps) {
    if (all(equal(uvec2(pc.shadows), uvec2(0u)))) return vec3(1.0);
    vec3 light;
    float edge;
    if (STUDIO) {
        hair_through(SUN_NEAR_FIELD, p_world, p_extinction, HAIR_SPREAD, p_taps, light, edge);
        return light;
    }
    vec3 sum = vec3(0.0);
    float rest = 1.0;
    for (uint c = SUN_DYNAMIC0; c <= SUN_DYNAMIC1 && rest > 0.0; c++) {
        if (!hair_through(c, p_world, p_extinction, HAIR_SPREAD, p_taps, light, edge)) continue;
        const float fade = smoothstep(1.0 - SUN_SHADOW_BLEND, 1.0 - SUN_SHADOW_MARGIN, edge);
        sum += light * (rest * (1.0 - fade));
        rest *= fade;
    }
    if (rest < 1.0) sum *= sun_terrain(pc.shadows, pc.direct_light, p_world, p_n, 1u);
    if (rest > 0.0) sum += rest * sun_far(pc.shadows, pc.direct_light, p_world, p_n, 1u);
    if (max(sum.r, max(sum.g, sum.b)) > 0.0 && hair_through(SUN_NEAR_FIELD, p_world, p_extinction, HAIR_SPREAD, p_taps, light, edge)) {
        sum = min(sum, mix(light, vec3(1.0), smoothstep(1.0 - SUN_SHADOW_BLEND, 1.0 - SUN_SHADOW_MARGIN, edge)));
    }
    return sum;
}

const float HAIR_RIM = 0.45;
const float HAIR_OPEN_FULL = 0.36;
const float HAIR_GAP_DEPTH = 1.6;

ShadeResult shade_hair(ShadePoint p_s, ShadeLight p_light, vec3 p_facing, vec3 p_color, vec3 p_fibre_light) {
    const float shine = hair_shine(p_s.metallic);
    const float width = hair_roughness(p_s.roughness, p_s.custom_value);
    const vec3 clear = pow(vec3(p_s.ao), 1.0 + 0.5 * hair_absorption(p_color)) * mix(1.0, p_light.screen.open, 0.35);
    const float gap = pow(clamp(p_s.ao / HAIR_OPEN_FULL, 0.0, 1.0), HAIR_GAP_DEPTH);
    const vec3 fibre_light = p_fibre_light * gap;
    ShadeResult r;
    r.scatter = 0.0;
    r.irradiance = (far_light(normalize(p_s.n + p_facing * 0.35)) * HAIR_FILL + p_light.screen.near) * clear;
    r.radiance = p_color * r.irradiance;
    if (p_light.visibility > 0.0) {
        const vec3 light = pc.direct_light.illuminance;
        r.irradiance += light * fibre_light / PI;
        r.radiance += light * (hair_fibre(p_s.axis, p_s.v, p_light.l, p_color, width, shine, p_s.model_value) * fibre_light + hair_multiple(p_s.n, p_s.axis, p_facing, p_light.l, p_color, fibre_light));
    }
    if (STUDIO) {
        const vec3 rim_through = hair_rim(p_s.world, hair_extinction(p_color)) * gap;
        r.radiance += pc.direct_light.rim_illuminance * HAIR_RIM * (hair_fibre(p_s.axis, p_s.v, p_light.rim_l, p_color, width, shine, p_s.model_value) * rim_through + hair_multiple(p_s.n, p_s.axis, p_facing, p_light.rim_l, p_color, rim_through));
    }
    r.radiance += p_light.reflection * hair_reflection(p_color, shine) * clear * clear;
    return r;
}

#endif
