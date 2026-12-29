#ifndef SUN_CASCADE_CULL_GLSL
#define SUN_CASCADE_CULL_GLSL

#extension GL_EXT_buffer_reference_uvec2 : require

#include "lighting/direct_light.glsl"
#include "shadows/sun_receiver_common.glsl"

const float SUN_RECEIVER_FILTER_TEXELS = 4.0;
const float SUN_RECEIVER_TEXELS = 2048.0;

const uint SUN_VOLUME_OUTSIDE = 0u;
const uint SUN_VOLUME_CROSSING = 1u;
const uint SUN_VOLUME_INSIDE = 2u;

uint sun_volume_test(DirectLightBuffer p_light, uint p_cascade, vec3 p_center, float p_radius) {
    const uint count = p_light.cascade_plane_count[p_cascade];
    const uint base = p_cascade * SUN_CASCADE_MAX_PLANES;
    uint result = SUN_VOLUME_INSIDE;
    for (uint i = 0u; i < count; i++) {
        const vec4 plane = p_light.cascade_planes[base + i];
        const float d = dot(plane.xyz, p_center) + plane.w;
        if (d < -p_radius) return SUN_VOLUME_OUTSIDE;
        if (d < p_radius) result = SUN_VOLUME_CROSSING;
    }
    return result;
}

bool sun_no_receivers(SunReceiverBuffer p_receivers, uint p_cascade, mat4 p_vp, vec4 p_params, vec3 p_center, float p_radius) {
    if (all(equal(uvec2(p_receivers), uvec2(0u)))) return false;
    const vec3 s = (p_vp * vec4(p_center, 1.0)).xyz;
    const float near_depth = s.z - p_radius * p_params.w;
    if (near_depth <= 0.0) return false;
    const float margin = p_radius * p_params.z + p_params.x * p_params.z + SUN_RECEIVER_FILTER_TEXELS * 2.0 / SUN_RECEIVER_TEXELS;
    const vec2 lo = clamp((s.xy - margin) * 0.5 + 0.5, vec2(0.0), vec2(1.0));
    const vec2 hi = clamp((s.xy + margin) * 0.5 + 0.5, vec2(0.0), vec2(1.0));
    const vec2 span = (hi - lo) * float(SUN_RECEIVER_SIZE);
    const uint level = min(uint(ceil(log2(max(max(span.x, span.y), 1.0)))), SUN_RECEIVER_LEVELS - 1u);
    const uint size = SUN_RECEIVER_SIZE >> level;
    const uvec2 a = min(uvec2(lo * float(size)), uvec2(size - 1u));
    const uvec2 b = min(uvec2(hi * float(size)), uvec2(size - 1u));
    const uint base = p_cascade * SUN_RECEIVER_CELLS + sun_receiver_level_offset(level);
    uint deepest = 0u;
    for (uint y = a.y; y <= b.y; y++) {
        for (uint x = a.x; x <= b.x; x++) deepest = max(deepest, p_receivers.data[base + y * size + x]);
    }
    return near_depth > uintBitsToFloat(deepest) + 2.0 * p_params.y;
}

#endif
