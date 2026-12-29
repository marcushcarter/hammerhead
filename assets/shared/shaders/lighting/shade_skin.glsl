#ifndef SHADE_SKIN_GLSL
#define SHADE_SKIN_GLSL

#include "common/constants.glsl"
#include "lighting/shade_types.glsl"
#include "lighting/skin_thickness.glsl"
#include "shading/skin.glsl"

ShadeResult shade_skin(ShadePoint p_s, ShadeLight p_light) {
    const vec3 f0 = vec3(SKIN_F0);
    const float open = p_s.ao * p_light.screen.open;
    const float body_l = dot(p_s.body_n, p_light.l);
    const float n_dot_l = clamp(dot(p_s.n, p_light.l), 0.0, 1.0);
    const float n_dot_v = max(dot(p_s.n, p_s.v), 1e-4);
    const float soft = light_alpha();
    const vec3 rim = p_light.rim * (clamp(dot(p_s.body_n, p_light.rim_l), 0.0, 1.0) * open);
    vec3 edge = vec3(0.0);
    if (rim.r > 0.0) edge = brdf_specular(p_s.body_n, p_s.v, p_light.rim_l, f0, brdf_alpha(p_s.roughness, 0.0));
    ShadeResult r;
    r.scatter = p_s.model_value;
    r.irradiance = p_light.sun * (max(body_l, 0.0) / PI) + p_light.ambient * brdf_color_ao(open, p_s.albedo) + p_light.screen.near * p_s.ao + rim / PI;
    if (p_s.metallic > 0.0 && body_l < 0.125) {
        const float thickness = skin_thickness(p_s.pixel, p_s.world, p_s.body_n);
        if (thickness >= 0.0) r.irradiance += pc.direct_light.illuminance * skin_transmit(thickness, body_l, p_s.metallic);
    }
    r.radiance = (p_light.ambient + p_light.sun * (clamp(body_l + 0.3, 0.0, 1.0) / PI)) * (skin_fuzz(dot(p_s.body_n, p_s.v)) * open) + edge * rim;
    if (n_dot_l > 0.0 && p_light.shadow > 0.0) {
        const vec3 sharp = brdf_specular(p_s.n, p_s.v, p_light.l, f0, brdf_alpha(p_s.roughness, soft));
        const vec3 oil = brdf_specular(p_s.n, p_s.v, p_light.l, f0, brdf_alpha(p_s.roughness * SKIN_OIL_ROUGHNESS, soft));
        r.radiance += mix(sharp, oil, SKIN_OIL_MIX) * p_light.sun * (n_dot_l * p_s.custom_value);
    }
    r.radiance += brdf_env(f0, p_s.roughness, n_dot_v) * p_light.reflection * (brdf_specular_occlusion(n_dot_v, open, p_s.roughness) * p_s.custom_value);
    return r;
}

#endif
