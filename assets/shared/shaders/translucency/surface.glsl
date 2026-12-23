#ifndef TRANSLUCENCY_SURFACE_GLSL
#define TRANSLUCENCY_SURFACE_GLSL

#extension GL_EXT_nonuniform_qualifier : require

#include "translucency/draw.glsl"

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 2) uniform sampler u_samplers[];

const float TRANSLUCENCY_ALPHA_MIN = 1.0 / 255.0;

Material translucency_material(uint p_item) {
    return pc.geometry.materials.data[pc.materials.data[pc.list.draws[translucency_draw(pc.bin, p_item)].first_index / 3u + uint(gl_PrimitiveID)]];
}

float translucency_coverage(Material p_m, vec2 p_uv) {
    const uint mode = material_alpha_mode(p_m);
    if (p_m.mask_tex == TEXTURE_NONE || (mode != ALPHA_MASKED && mode != ALPHA_BLEND)) return 1.0;
    const float a = texture(sampler2D(u_textures[nonuniformEXT(p_m.mask_tex)], u_samplers[pc.sampler_index]), p_uv)[material_mask_channel(p_m)];
    return mode == ALPHA_MASKED ? (a < p_m.alpha_cutoff ? 0.0 : 1.0) : a;
}

#endif
