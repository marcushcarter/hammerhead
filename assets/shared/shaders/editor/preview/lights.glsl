#ifndef LIGHTS_GLSL
#define LIGHTS_GLSL

#include "common/constants.glsl"
#include "editor/preview/scatter.glsl"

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

#endif
