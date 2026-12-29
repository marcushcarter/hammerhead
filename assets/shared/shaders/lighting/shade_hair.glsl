#ifndef SHADE_HAIR_GLSL
#define SHADE_HAIR_GLSL

#include "common/constants.glsl"
#include "lighting/hair_shadow.glsl"
#include "lighting/shade_types.glsl"
#include "shading/hair.glsl"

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
