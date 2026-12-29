#ifndef SKIN_THICKNESS_GLSL
#define SKIN_THICKNESS_GLSL

#include "common/noise.glsl"
#include "common/constants.glsl"
#include "shadows/sun_shadow.glsl"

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

#endif
