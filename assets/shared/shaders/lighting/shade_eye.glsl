#ifndef SHADE_EYE_GLSL
#define SHADE_EYE_GLSL

#include "common/constants.glsl"
#include "lighting/eye_lids.glsl"
#include "lighting/eye_reflection.glsl"
#include "lighting/shade_types.glsl"
#include "shading/eye.glsl"

const float EYE_SUN_MAX = 24.0;
const float EYE_LID_KEY = 0.65;
const float EYE_TEAR_ALPHA = 0.22;

ShadeResult shade_eye(ShadePoint p_s, ShadeLight p_light, EyeLids p_lids, float p_radius, float p_iris) {
    const vec3 wet_n = p_lids.normal;
    const float open = p_s.ao * p_light.screen.open;
    const float mirror_f = eye_fresnel(max(dot(wet_n, p_s.v), 0.05));
    const float wet_l = clamp(dot(wet_n, p_light.l), 0.0, 1.0);
    const float wet_open = mix(open * p_lids.open, open, p_lids.tear);
    const float softbox = pc.direct_light.angular_radius;
    vec3 key = eye_sclera_light(dot(p_s.body_n, p_light.l));
    vec3 sky = p_light.ambient;
    if (p_iris > 0.0) {
        const vec3 hit = eye_iris_hit(-p_s.v, p_s.n, p_s.axis, p_radius);
        key = mix(key, vec3(eye_iris_light(p_s.axis, hit, p_light.l, p_s.metallic * 2.0 - 1.0, p_s.model_value)), p_iris);
        sky = mix(sky, far_light(eye_sky_normal(p_s.axis, hit)) * mix(1.0, eye_sky_scale(length(hit)), p_s.model_value), p_iris);
    }
    ShadeResult r;
    r.scatter = EYE_SCATTER * (1.0 - p_iris);
    r.irradiance = (p_light.sun * key * (mix(1.0, p_lids.open, EYE_LID_KEY) / PI) + (sky * p_light.screen.open + p_light.screen.near) * p_lids.open) * p_lids.tint * (p_s.ao * (1.0 - mirror_f));
    r.radiance = vec3(0.0);
    if (softbox > EYE_SOFTBOX_MIN) {
        r.radiance = p_light.sun * (min(mirror_f / (PI * softbox * softbox), EYE_SUN_MAX) * (1.0 - smoothstep(softbox * 0.85, softbox * 1.1, length(p_light.mirror - p_light.l))));
    } else if (wet_l > 0.0 && p_light.shadow > 0.0) {
        const float alpha = max(brdf_alpha(p_s.roughness, light_alpha()), EYE_TEAR_ALPHA * min(p_lids.tear * 8.0, 1.0));
        r.radiance = min(brdf_specular(wet_n, p_s.v, p_light.l, vec3(EYE_F0), alpha) * wet_l, vec3(EYE_SUN_MAX)) * p_light.sun;
    }
    if (pc.reflections != 0u) {
        const vec3 traced = eye_reflection(p_s.pixel, p_s.world, p_s.linear, p_light.mirror, p_light.reflection, wet_open, far_light(-p_light.mirror) + p_light.sun * 0.1);
        r.radiance += mix(traced, max(p_light.reflection, p_light.ambient) * p_s.ao, p_lids.tear) * mirror_f;
    }
    return r;
}

#endif
