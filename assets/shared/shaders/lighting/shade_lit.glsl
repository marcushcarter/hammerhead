#ifndef SHADE_LIT_GLSL
#define SHADE_LIT_GLSL

#include "common/constants.glsl"
#include "lighting/shade_types.glsl"
#include "lighting/brdf.glsl"
#include "lighting/foliage.glsl"

ShadeResult shade_lit(ShadePoint p_s, ShadeLight p_light, vec3 p_emissive, vec3 p_through, bool p_foliage) {
    const vec3 f0 = brdf_f0(p_s.albedo, p_s.metallic);
    const float open = p_s.ao * p_light.screen.open;
    const float raw_l = dot(p_s.n, p_light.l);
    const float n_dot_l = clamp(raw_l, 0.0, 1.0);
    const float n_dot_v = max(dot(p_s.n, p_s.v), 1e-4);
    const float rim_dot = dot(p_s.n, p_light.rim_l);
    const vec3 rim_through = p_foliage ? p_light.rim * (foliage_transmit(rim_dot, dot(p_s.v, p_light.rim_l)) * open) : vec3(0.0);
    const vec3 rim = p_light.rim * (clamp(rim_dot, 0.0, 1.0) * open);
    vec3 sharp = vec3(0.0);
    if (n_dot_l > 0.0 && p_light.shadow > 0.0) sharp = brdf_specular(p_s.n, p_s.v, p_light.l, f0, brdf_alpha(p_s.roughness, light_alpha()));
    vec3 edge = vec3(0.0);
    if (rim.r > 0.0) edge = brdf_specular(p_s.n, p_s.v, p_light.rim_l, f0, brdf_alpha(p_s.roughness, 0.0));
    const vec3 diffuse = p_s.albedo * (1.0 - p_s.metallic);
    const vec3 bounce = p_light.ambient * p_light.screen.open + p_light.screen.near;
    ShadeResult r;
    r.scatter = 0.0;
    r.irradiance = bounce * p_s.ao + p_light.sun * (n_dot_l / PI) + rim / PI;
    r.radiance = (diffuse / PI + sharp) * p_light.sun * n_dot_l + (diffuse / PI + edge) * rim + diffuse * bounce * p_s.ao + p_emissive;
    if (p_foliage) r.radiance += p_through * (p_light.sun * foliage_transmit(raw_l, dot(p_s.v, p_light.l)) + rim_through + far_light(-p_s.n) * open);
    if (pc.reflections != 0u) r.radiance += brdf_env(f0, p_s.roughness, n_dot_v) * (p_light.ambient + p_light.screen.near) * brdf_specular_occlusion(n_dot_v, open, p_s.roughness);
    return r;
}

#endif
