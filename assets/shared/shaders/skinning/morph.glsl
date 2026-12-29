#ifndef MORPH_GLSL
#define MORPH_GLSL

#include "geometry/geometry.glsl"
#include "common/camera.glsl"
#include "geometry/instances.glsl"

const uint MORPH_HEADER_WORDS = 12u;
const uint MORPH_LOD_WORD = 6u;
const uint MORPH_ENTRY_WORDS = 3u;
const uint MORPHS_PER_JOINT = 12u;
const uint MORPH_ROWS_PER_JOINT = 6u;

float meshlet_morph_radius(SkinInstance p_skin, uint p_skin_format) {
    return p_skin.morphs == MORPH_NONE ? 0.0 : unpackHalf2x16(p_skin_format >> 16u).x;
}

float morph_weight(JointBuffer p_rows, uint p_base, uint p_morph, uint p_frame) {
    return p_rows.data[(p_base + p_morph / MORPHS_PER_JOINT) * MORPH_ROWS_PER_JOINT + p_frame + (p_morph % MORPHS_PER_JOINT) / 4u][p_morph % 4u];
}

vec3 morph_normal_delta(uint p_v) {
    return max(vec3(int(p_v << 22u) >> 22, int(p_v << 12u) >> 22, int(p_v << 2u) >> 22) / 511.0, vec3(-1.0)) * 2.0;
}

bool morph_vertex(CameraBuffer p_camera, GeometryBuffer p_geometry, SkinInstance p_skin, uint p_skin_format, uint p_lod, uint p_vertex, uint p_frame, inout vec3 r_position, inout vec3 r_normal) {
    if (p_skin.morphs == MORPH_NONE || (p_skin_format >> 16u) == 0u) return false;
    UintBuffer words = p_geometry.morphs;
    JointBuffer rows = p_camera.joints;
    const uint base = p_skin.morphs;
    const uint at = base + MORPH_HEADER_WORDS + words.data[base + MORPH_LOD_WORD + p_lod] + p_vertex;
    const uint first = words.data[at];
    const uint last = words.data[at + 1u];
    if (first == last) return false;
    const float scale = uintBitsToFloat(words.data[base + 1u]);
    const uint entries = base + words.data[base + 2u];
    vec3 dp = vec3(0.0);
    vec3 dn = vec3(0.0);
    for (uint i = first; i < last; i++) {
        const uint e = entries + i * MORPH_ENTRY_WORDS;
        const uint zm = words.data[e + 1u];
        const float w = morph_weight(rows, p_skin.morph_base, zm >> 16u, p_frame);
        if (w == 0.0) continue;
        dp += w * vec3(unpackSnorm2x16(words.data[e]), unpackSnorm2x16(zm).x);
        dn += w * morph_normal_delta(words.data[e + 2u]);
    }
    r_position += dp * scale;
    r_normal = normalize(r_normal) + dn;
    return true;
}

#endif
