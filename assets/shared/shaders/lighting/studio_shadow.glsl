#ifndef STUDIO_SHADOW_GLSL
#define STUDIO_SHADOW_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"
#include "shadows/sun_shadow.glsl"

const float STUDIO_SOFTNESS = 0.1;
const float STUDIO_SEARCH = 0.01;
const float STUDIO_PENUMBRA_MIN = 0.0007;
const float STUDIO_PENUMBRA_MAX = 0.03;
const float STUDIO_OFFSET = 0.0022;
const float STUDIO_BIAS = 0.0007;
const float STUDIO_RIM_SPREAD = 0.006;
const float STUDIO_RIM_OFFSET = 0.003;
const float STUDIO_RIM_BIAS = 0.0022;
const uint STUDIO_SEARCH_TAPS = 8u;
const uint STUDIO_FILTER_TAPS = 12u;
const uint STUDIO_RIM_TAPS = 4u;

vec2 studio_disc(uint p_index, uint p_count, float p_angle) {
    const float a = float(p_index) * 2.3999632 + p_angle;
    return sqrt((float(p_index) + 0.5) / float(p_count)) * vec2(cos(a), sin(a));
}

float studio_shadow(uint p_cascade, vec3 p_world, vec3 p_n) {
    const uint index = pc.shadows.index[p_cascade];
    const vec4 params = pc.direct_light.cascade_params[p_cascade];
    if (index == SUN_SHADOW_NONE || params.z == 0.0) return 1.0;
    const bool rim = p_cascade != SUN_NEAR_FIELD;
    const vec3 s = (pc.direct_light.cascade_view_proj[p_cascade] * vec4(p_world + p_n * max(params.x, rim ? STUDIO_RIM_OFFSET : STUDIO_OFFSET), 1.0)).xyz;
    if (max(abs(s.x), abs(s.y)) >= 1.0 - SUN_SHADOW_MARGIN || s.z >= 1.0) return 1.0;
    const vec2 uv = s.xy * 0.5 + 0.5;
    const float to_uv = 0.5 * params.z;
    const float ref = s.z - max(params.y, (rim ? STUDIO_RIM_BIAS : STUDIO_BIAS) * params.w);
    const float angle = 2.0 * PI * interleaved_noise(vec2(shade_pixel) + 5.588238 * float(pc.frame & 63u));
    float radius = STUDIO_RIM_SPREAD;
    uint taps = STUDIO_RIM_TAPS;
    if (!rim) {
        const vec2 size = vec2(textureSize(u_textures[nonuniformEXT(index)], 0));
        float sum = 0.0;
        float count = 0.0;
        for (uint i = 0u; i < STUDIO_SEARCH_TAPS; i++) {
            const vec2 t = uv + studio_disc(i, STUDIO_SEARCH_TAPS, angle) * (STUDIO_SEARCH * to_uv);
            const float d = texelFetch(u_textures[nonuniformEXT(index)], clamp(ivec2(t * size), ivec2(0), ivec2(size) - 1), 0).r;
            if (d < ref) {
                sum += d;
                count += 1.0;
            }
        }
        if (count == 0.0) return 1.0;
        radius = clamp((ref - sum / count) / params.w * max(STUDIO_SOFTNESS, pc.direct_light.angular_radius), STUDIO_PENUMBRA_MIN, STUDIO_PENUMBRA_MAX);
        taps = STUDIO_FILTER_TAPS;
    }
    float lit = 0.0;
    for (uint i = 0u; i < taps; i++) lit += sun_tap(index, pc.shadows.sampler_index, uv + studio_disc(i, taps, angle) * (radius * to_uv), ref);
    return lit / float(taps);
}

vec3 rim_light(vec3 p_world, vec3 p_n) {
    if (all(equal(uvec2(pc.shadows), uvec2(0u)))) return pc.direct_light.rim_illuminance;
    return pc.direct_light.rim_illuminance * studio_shadow(SUN_DYNAMIC0, p_world, p_n);
}

float sun_shadow_maps(vec3 p_world, vec3 p_n) {
    if (all(equal(uvec2(pc.shadows), uvec2(0u)))) return 1.0;
    if (STUDIO) return studio_shadow(SUN_NEAR_FIELD, p_world, p_n);
    return sun_visibility(pc.shadows, pc.direct_light, p_world, p_n, 1u);
}

#endif
