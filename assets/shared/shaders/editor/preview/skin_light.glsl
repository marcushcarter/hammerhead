#ifndef SKIN_LIGHT_GLSL
#define SKIN_LIGHT_GLSL

#include "common/constants.glsl"
#include "editor/preview/lights.glsl"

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
