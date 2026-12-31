#ifndef SHADE_SKIN_GLSL
#define SHADE_SKIN_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"
#include "shadows/sun_shadow.glsl"
#include "lighting/shade_types.glsl"
#include "lighting/skin.glsl"

const float SKIN_THICKNESS_OFFSET = 0.002;
const float SKIN_THICKNESS_SPREAD = 0.002;

float skin_thickness(ivec2 p_pixel, vec3 p_world, vec3 p_n) {
    if (all(equal(uvec2(pc.shadows), uvec2(0u)))) return -1.0;
    const float angle = 2.0 * PI * interleaved_noise(vec2(p_pixel) + 5.588238 * float(pc.frame & 63u));
    float thickness = -1.0;
    for (uint c = SUN_NEAR_FIELD; c <= SUN_DYNAMIC1; c++) {
        const uint index = pc.shadows.index[c];
        const vec4 params = pc.direct_light.cascade_params[c];
        if (index == SUN_SHADOW_NONE || params.z == 0.0) continue;
        const vec3 s = (pc.direct_light.cascade_view_proj[c] * vec4(p_world - p_n * SKIN_THICKNESS_OFFSET, 1.0)).xyz;
        if (max(abs(s.x), abs(s.y)) >= 1.0 - SUN_SHADOW_MARGIN || s.z >= 1.0) continue;
        const ivec2 size = textureSize(u_textures[nonuniformEXT(index)], 0);
        const vec2 center = (s.xy * 0.5 + 0.5) * vec2(size);
        const float spread = max(SKIN_THICKNESS_SPREAD * 0.5 * params.z * float(size.x), 1.0);
        float sum = 0.0;
        for (uint i = 0u; i < 3u; i++) {
            const float a = angle + float(i) * 2.0943951;
            const ivec2 t = clamp(ivec2(center + vec2(cos(a), sin(a)) * spread), ivec2(0), size - 1);
            sum += max(s.z - texelFetch(u_textures[nonuniformEXT(index)], t, 0).r, 0.0);
        }
        thickness = max(thickness, sum / (3.0 * params.w));
        if (c != SUN_NEAR_FIELD || STUDIO) break;
    }
    return thickness;
}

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
