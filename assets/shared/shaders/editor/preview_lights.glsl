#ifndef PREVIEW_LIGHTS_GLSL
#define PREVIEW_LIGHTS_GLSL

#include "common/constants.glsl"
#include "editor/preview_surface.glsl"

float luma(vec3 p_c) { return dot(p_c, LUMA); }

void basis(vec3 p_n, out vec3 r_t, out vec3 r_b) {
    r_t = normalize(cross(abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), p_n));
    r_b = cross(p_n, r_t);
}

vec3 sample_cosine(vec3 p_n, vec2 p_u) {
    const float r = sqrt(p_u.x);
    const float a = 2.0 * PI * p_u.y;
    vec3 t, b;
    basis(p_n, t, b);
    return normalize(t * (r * cos(a)) + b * (r * sin(a)) + p_n * sqrt(max(1.0 - p_u.x, 1e-6)));
}

vec3 sample_hemisphere(vec3 p_n, vec2 p_u) {
    const float r = sqrt(max(1.0 - p_u.x * p_u.x, 0.0));
    const float a = 2.0 * PI * p_u.y;
    vec3 t, b;
    basis(p_n, t, b);
    return normalize(t * (r * cos(a)) + b * (r * sin(a)) + p_n * max(p_u.x, 1e-4));
}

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

struct Light {
    vec3 position;
    vec3 x;
    vec3 y;
    vec3 facing;
    float half_size;
    float area;
    float radiance;
    bool disk;
};

const uint LIGHT_COUNT = 2u;
const float LIGHT_CHANCE[LIGHT_COUNT] = float[LIGHT_COUNT](0.7, 0.3);
const Light LIGHTS[LIGHT_COUNT] = Light[LIGHT_COUNT](
    Light(vec3(-4.1436, 3.5836, 3.3057), vec3(-0.22224, -0.82281, 0.52312), vec3(0.73063, 0.21476, 0.64814), vec3(0.64562, -0.52623, -0.55346), 0.58929, 1.09096, 204.6, true),
    Light(vec3(-1.8186, 1.6643, -3.8732), vec3(0.13668, 0.97134, 0.19454), vec3(0.90163, -0.04062, -0.43061), vec3(0.41036, -0.23426, 0.88134), 0.71429, 2.04082, 15.915, false)
);

float light_pdf(Light p_light, float p_distance, float p_facing) { return p_distance * p_distance / max(p_light.area * p_facing, 1e-6); }

float power_weight(float p_a, float p_b) { return p_a * p_a / max(p_a * p_a + p_b * p_b, 1e-20); }

vec3 light_direct(Surface p_s, vec3 p_v, uint p_light, vec3 p_chances) {
    const Light light = LIGHTS[p_light];
    const vec2 u = random2();
    vec2 offset;
    if (light.disk) {
        const float a = 2.0 * PI * u.y;
        offset = sqrt(u.x) * vec2(cos(a), sin(a));
    } else offset = u * 2.0 - 1.0;
    const vec3 target = light.position + (light.x * offset.x + light.y * offset.y) * light.half_size;
    const vec3 delta = target - p_s.position;
    const float distance_to = length(delta);
    const vec3 l = delta / distance_to;
    const float facing = -dot(light.facing, l);
    if (facing <= 0.0) return vec3(0.0);
    const float pdf = light_pdf(light, distance_to, facing);

    vec3 result = vec3(0.0);
    const vec3 f = evaluate(p_s, p_v, l);
    if (max(f.r, max(f.g, f.b)) > 0.0) {
        const vec3 origin = p_s.position + p_s.facet * (dot(p_s.facet, l) > 0.0 ? RAY_OFFSET : -RAY_OFFSET);
        const float lit = visibility(origin, l, distance_to);
        const float weight = p_s.model == MODEL_HAIR ? 1.0 : power_weight(pdf, scatter_pdf(p_s, p_v, l, p_chances));
        result = f * (lit * weight);
    }
    if (p_s.model == MODEL_SKIN && p_s.metallic > 0.0 && p_s.diffuse_scale > 0.0 && dot(p_s.body, l) < 0.125) {
        Hit exit;
        trace_shape(p_s.position - p_s.facet * RAY_OFFSET, l, distance_to, TRACE_SOLID, exit);
        if (exit.tri != NONE) {
            const vec3 transmit = skin_transmit(exit.t * SHAPE_METERS, dot(p_s.body, l), p_s.metallic);
            if (transmit.r > 1e-4) result += p_s.albedo * transmit * (p_s.diffuse_scale * visibility(p_s.position + l * (exit.t + RAY_OFFSET * 4.0), l, distance_to - exit.t));
        }
    }
    return result * (light.radiance / pdf);
}

vec3 light_seen(vec3 p_origin, vec3 p_direction, float p_far, float p_pdf, vec3 p_scatter, out bool r_hit) {
    r_hit = false;
    vec3 result = vec3(0.0);
    float nearest = p_far;
    for (uint i = 0u; i < LIGHT_COUNT; i++) {
        const Light light = LIGHTS[i];
        const float facing = -dot(light.facing, p_direction);
        if (facing <= 0.0) continue;
        const float t = -dot(light.position - p_origin, light.facing) / facing;
        if (t <= 0.0 || t >= nearest) continue;
        const vec3 local = p_origin + p_direction * t - light.position;
        const vec2 at = vec2(dot(local, light.x), dot(local, light.y)) / light.half_size;
        if (light.disk ? dot(at, at) > 1.0 : max(abs(at.x), abs(at.y)) > 1.0) continue;
        nearest = t;
        r_hit = true;
        const float distance_to = length(p_origin + p_direction * t - p_scatter);
        result = vec3(light.radiance * power_weight(p_pdf, light_pdf(light, distance_to, facing)));
    }
    return result;
}

void subsurface_exit(inout Surface r_s, vec3 p_direction, uint p_channel) {
    const float radius = r_s.extra * SKIN_SCATTER_RADIUS_MAX / SHAPE_METERS;
    const vec2 pick = random2();
    const vec2 u = random2();
    if (radius < 1e-4) return;
    const float narrow = SKIN_PROFILE_NARROW[p_channel] * radius;
    const float wide = SKIN_PROFILE_WIDE[p_channel] * radius;
    const float narrow_share = SKIN_PROFILE_NARROW_SHARE * narrow * narrow;
    const float sigma = pick.y * (narrow_share + SKIN_PROFILE_WIDE_SHARE * wide * wide) < narrow_share ? narrow : wide;
    const float r = sigma * sqrt(-2.0 * log(max(1.0 - u.x, 1e-6)));
    const float a = 2.0 * PI * u.y;
    vec3 t, b;
    basis(r_s.facet, t, b);
    const vec3 origin = r_s.position + (t * cos(a) + b * sin(a)) * r + r_s.facet * radius;
    Hit hit;
    trace_shape(origin, -r_s.facet, radius * 2.0, TRACE_SOLID, hit);
    if (hit.tri == NONE || hit.back || pc.attributes.data[hit.tri].slot != 0u) return;
    const vec3 albedo = r_s.albedo;
    r_s = surface_shape(hit, origin - r_s.facet * hit.t, p_direction);
    r_s.albedo = albedo;
}

vec3 skin_direct(inout Surface r_s, vec3 p_direction) {
    const uint dimension = g_dimension;
    const uint seed = g_random;
    const Surface entry = r_s;
    vec3 light = vec3(0.0);
    for (uint channel = 0u; channel < 3u; channel++) {
        g_dimension = dimension;
        g_random = seed;
        Surface s = entry;
        subsurface_exit(s, p_direction, channel);
        s.diffuse_scale = 2.0;
        s.specular_scale = 0.0;
        const vec3 chances = lobe_chances(s, s.body);
        for (uint i = 0u; i < LIGHT_COUNT; i++) light[channel] += light_direct(s, s.body, i, chances)[channel];
        if (channel == 1u) r_s = s;
    }
    return light;
}

#endif
