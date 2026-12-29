#ifndef SCATTER_GLSL
#define SCATTER_GLSL

#include "common/constants.glsl"
#include "editor/preview/surface.glsl"
#include "editor/preview/sampling.glsl"

vec3 surface_f0(Surface p_s) {
    if (p_s.model == MODEL_EYE) return vec3(EYE_F0);
    return p_s.model == MODEL_SKIN ? vec3(SKIN_F0) : brdf_f0(p_s.albedo, p_s.metallic);
}

float surface_alpha(Surface p_s) { return brdf_alpha(p_s.roughness, 0.0); }

vec3 evaluate(Surface p_s, vec3 p_v, vec3 p_l) {
    const float n_dot_l = dot(p_s.normal, p_l);
    if (p_s.model == MODEL_HAIR) {
        const vec3 color = hair_color(p_s.albedo);
        return hair_fibre(p_s.axis, p_v, p_l, color, hair_roughness(p_s.roughness, p_s.value), hair_shine(p_s.metallic), p_s.extra) + hair_multiple(p_s.normal, p_s.axis, hair_facing(p_s.axis, p_v), p_l, color, vec3(1.0));
    }
    const bool above = n_dot_l > 0.0 && dot(p_s.facet, p_l) > 0.0;
    vec3 diffuse = vec3(0.0);
    vec3 specular = vec3(0.0);
    if (above && p_s.specular_scale > 0.0) specular = brdf_specular(p_s.normal, p_v, p_l, surface_f0(p_s), surface_alpha(p_s)) * n_dot_l;
    if (p_s.model == MODEL_SKIN) {
        if (above) {
            if (p_s.specular_scale > 0.0) specular = mix(specular, brdf_specular(p_s.normal, p_v, p_l, vec3(SKIN_F0), brdf_alpha(p_s.roughness * SKIN_OIL_ROUGHNESS, 0.0)) * n_dot_l, SKIN_OIL_MIX) * p_s.value;
            specular += vec3(skin_fuzz(dot(p_s.body, p_v)) * clamp(dot(p_s.body, p_l) + 0.3, 0.0, 1.0) / PI);
        }
        if (dot(p_s.facet, p_l) > 0.0) diffuse = p_s.albedo * (max(dot(p_s.body, p_l), 0.0) / PI);
    } else if (p_s.model == MODEL_EYE) {
        const float iris = gbuffer_eye_iris(p_s.value);
        vec3 light = eye_sclera_light(dot(p_s.body, p_l));
        if (iris > 0.0) light = mix(light, vec3(eye_iris_light(p_s.axis, eye_iris_hit(-p_v, p_s.normal, p_s.axis, p_s.value), p_l, p_s.fiber, p_s.extra)), iris);
        diffuse = p_s.albedo * light * (p_s.ao * (1.0 - eye_fresnel(dot(p_s.normal, p_v))) / PI);
    } else {
        if (above) diffuse = p_s.albedo * ((1.0 - p_s.metallic) * n_dot_l / PI);
        if (p_s.model == MODEL_FOLIAGE) diffuse += p_s.through * foliage_transmit(n_dot_l, dot(p_v, p_l));
    }
    return diffuse * (p_s.opacity * p_s.diffuse_scale) + specular * p_s.specular_scale;
}

vec3 lobe_chances(Surface p_s, vec3 p_v) {
    const float gloss = luma(brdf_env(surface_f0(p_s), p_s.roughness, max(dot(p_s.normal, p_v), 1e-4))) * p_s.specular_scale;
    const float body = luma(p_s.albedo) * (p_s.model == MODEL_SKIN ? 1.0 : 1.0 - p_s.metallic) * p_s.opacity * p_s.diffuse_scale;
    const float back = luma(p_s.through) * p_s.diffuse_scale;
    vec3 chances = vec3(gloss, body, back);
    const float total = gloss + body + back;
    if (total <= 1e-6) return vec3(1.0, 0.0, 0.0);
    chances = max(chances / total, mix(vec3(0.0), vec3(0.1), greaterThan(chances, vec3(1e-4))));
    return chances / (chances.x + chances.y + chances.z);
}

float scatter_pdf(Surface p_s, vec3 p_v, vec3 p_l, vec3 p_chances) {
    const float n_dot_l = dot(p_s.normal, p_l);
    if (n_dot_l <= 0.0) return p_chances.z / (2.0 * PI);
    return p_chances.x * brdf_vndf_pdf(p_s.normal, p_v, p_l, surface_alpha(p_s)) + p_chances.y * n_dot_l / PI;
}

bool scatter(Surface p_s, vec3 p_v, vec3 p_chances, out vec3 r_direction, out vec3 r_weight, out float r_pdf) {
    const vec2 pick = random2();
    const vec2 u = random2();
    r_pdf = 0.0;
    if (p_s.model == MODEL_HAIR) {
        if (pick.x < 0.5) {
            const vec3 center = normalize(hair_facing(p_s.axis, p_v) + p_s.normal * 0.5);
            const vec3 h = brdf_sample_half(center, brdf_alpha(HAIR_REFLECTION_ROUGHNESS, 0.0), u.x, u.y);
            r_direction = reflect(-p_v, h);
            r_weight = hair_reflection(hair_color(p_s.albedo), hair_shine(p_s.metallic)) * 2.0;
        } else {
            r_direction = sample_cosine(p_s.normal, u);
            r_weight = min(p_s.albedo * HAIR_FILL, vec3(1.0)) * 2.0;
        }
        return dot(p_s.facet, r_direction) > 0.0;
    }
    if (pick.x < p_chances.x) r_direction = reflect(-p_v, brdf_sample_vndf(p_s.normal, p_v, surface_alpha(p_s), u.x, u.y));
    else if (pick.x < p_chances.x + p_chances.y) r_direction = sample_cosine(p_s.normal, u);
    else r_direction = sample_hemisphere(-p_s.normal, u);
    r_pdf = scatter_pdf(p_s, p_v, r_direction, p_chances);
    if (r_pdf <= 1e-8) return false;
    r_weight = evaluate(p_s, p_v, r_direction) / r_pdf;
    return max(r_weight.r, max(r_weight.g, r_weight.b)) > 0.0;
}

#endif
