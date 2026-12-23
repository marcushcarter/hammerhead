#ifndef RASTER_MASKED_GLSL
#define RASTER_MASKED_GLSL

#extension GL_EXT_nonuniform_qualifier : require

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 2) uniform sampler u_samplers[];

const float ALPHA_DITHER_RANGE = 0.96;
const float ALPHA_DITHER_BIAS = 0.02;

float raster_alpha_noise(vec2 p_pixel, uint p_frame) {
    return fract(52.9829189 * fract(dot(p_pixel + 5.588238 * float(p_frame), vec2(0.06711056, 0.00583715))));
}

bool raster_alpha_clipped(GeometryBuffer p_geometry, uint p_material, vec2 p_uv, uint p_sampler, uint p_dither) {
    const Material m = p_geometry.materials.data[p_material];
    if (m.mask_tex == TEXTURE_NONE) return false;
    const float alpha = texture(sampler2D(u_textures[nonuniformEXT(m.mask_tex)], u_samplers[p_sampler]), p_uv)[material_mask_channel(m)];
    if (p_dither == 0u || material_model(m) != MODEL_HAIR) return alpha < m.alpha_cutoff;
    const float coverage = clamp(alpha / max(2.0 * m.alpha_cutoff, 1e-3), 0.0, 1.0);
    return coverage < raster_alpha_noise(gl_FragCoord.xy, p_dither) * ALPHA_DITHER_RANGE + ALPHA_DITHER_BIAS;
}

#endif