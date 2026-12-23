#ifndef MATERIAL_GLSL
#define MATERIAL_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

const uint TEXTURE_NONE = 0xFFFFFFFFu;
const uint MATERIAL_DEFAULT = 0u;

const uint MATERIAL_FLAG_TWO_SIDED = 1u << 6u;
const uint MATERIAL_FLAG_UV = 1u << 15u;

const uint MODEL_DEFAULT_LIT = 0u;
const uint MODEL_UNLIT = 1u;
const uint MODEL_EYE = 2u;
const uint MODEL_HAIR = 3u;

struct Material {
    uint flags;
    uint mask_tex;
    float alpha_cutoff;
    uint color;
    uint base_tex;
    uint model_color;
    uint model_data;
    uint model_params;
};

layout(buffer_reference, scalar) readonly buffer MaterialBuffer { Material data[]; };

uint material_model(Material p_m) { return p_m.flags & 0xFu; }
uint material_alpha_mode(Material p_m) { return (p_m.flags >> 4u) & 0x3u; }
bool material_two_sided(Material p_m) { return (p_m.flags & MATERIAL_FLAG_TWO_SIDED) != 0u; }
uint material_mask_channel(Material p_m) { return (p_m.flags >> 7u) & 0x3u; }
bool material_has(Material p_m, uint p_flag) { return (p_m.flags & p_flag) != 0u; }

#endif
