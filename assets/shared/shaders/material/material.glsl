#ifndef MATERIAL_GLSL
#define MATERIAL_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

const uint TEXTURE_NONE = 0xFFFFFFFFu;
const uint MATERIAL_DEFAULT = 0u;

const uint MATERIAL_FLAG_TWO_SIDED = 1u << 6u;
const uint MATERIAL_FLAG_UV = 1u << 15u;
const uint MATERIAL_FLAG_NO_SHADOW = 1u << 17u;
const uint MATERIAL_FLAG_HAIR_STRIPS = 1u << 18u;

const uint MODEL_DEFAULT_LIT = 0u;
const uint MODEL_UNLIT = 1u;
const uint MODEL_EYE = 2u;
const uint MODEL_HAIR = 3u;
const uint MODEL_SKIN = 4u;
const uint MODEL_FOLIAGE = 5u;

struct Material {
    uint flags;
    uint mask_tex;
    float alpha_cutoff;
    uint color;
    uint base_tex;
    uint model_color;
    uint model_data;
    uint model_params;
    uint normal_tex;
    uint roughness_tex;
    uint metallic_tex;
    uint ao_tex;
    uint surface;
    uint model_extra;
    uint skin_tex;
    uint skin_params;
};

layout(buffer_reference, scalar) readonly buffer MaterialBuffer { Material data[]; };

uint material_model(Material p_m) { return p_m.flags & 0xFu; }
uint material_alpha_mode(Material p_m) { return (p_m.flags >> 4u) & 0x3u; }
bool material_two_sided(Material p_m) { return (p_m.flags & MATERIAL_FLAG_TWO_SIDED) != 0u; }
uint material_mask_channel(Material p_m) { return (p_m.flags >> 7u) & 0x3u; }
uint material_roughness_channel(Material p_m) { return (p_m.flags >> 9u) & 0x3u; }
uint material_metallic_channel(Material p_m) { return (p_m.flags >> 11u) & 0x3u; }
uint material_ao_channel(Material p_m) { return (p_m.flags >> 13u) & 0x3u; }
float material_roughness(Material p_m) { return float(p_m.surface & 0xFFu) / 255.0; }
float material_metallic(Material p_m) { return float((p_m.surface >> 8u) & 0xFFu) / 255.0; }
float material_ao_scale(Material p_m) { return float((p_m.surface >> 16u) & 0xFFu) / 255.0; }
float material_normal_scale(Material p_m) { return float(p_m.surface >> 24u) / 255.0; }
bool material_has(Material p_m, uint p_flag) { return (p_m.flags & p_flag) != 0u; }

const uint MATERIAL_LOD_DETAIL = 0u;
const uint MATERIAL_LOD_NORMAL = 1u;
const uint MATERIAL_LOD_SURFACE = 2u;
const vec2 MATERIAL_LOD_FADE[3] = vec2[3](vec2(1.0 / 256.0, 1.0 / 96.0), vec2(1.0 / 48.0, 1.0 / 16.0), vec2(1.0 / 12.0, 1.0 / 4.0));

float material_footprint(vec2 p_dx, vec2 p_dy) { return sqrt(abs(p_dx.x * p_dy.y - p_dx.y * p_dy.x)); }
float material_lod_fade(uint p_level, float p_footprint) { return smoothstep(MATERIAL_LOD_FADE[p_level].x, MATERIAL_LOD_FADE[p_level].y, p_footprint); }
float material_normal_lost(float p_footprint) { return smoothstep(MATERIAL_LOD_FADE[MATERIAL_LOD_DETAIL].x, MATERIAL_LOD_FADE[MATERIAL_LOD_NORMAL].y, p_footprint); }

vec3 material_normal(vec2 p_sample, float p_scale, vec3 p_t, vec3 p_b, vec3 p_n) {
    const vec2 e = p_sample * 2.0 - 1.0;
    return normalize((p_t * e.x + p_b * e.y) * p_scale + p_n * sqrt(max(1.0 - dot(e, e), 1e-4)));
}

bool material_tangents(vec3 p_e1, vec3 p_e2, vec2 p_d1, vec2 p_d2, vec3 p_n, out vec3 r_t, out vec3 r_b) {
    const float side = p_d1.x * p_d2.y - p_d2.x * p_d1.y < 0.0 ? -1.0 : 1.0;
    r_t = (p_e1 * p_d2.y - p_e2 * p_d1.y) * side;
    r_t -= p_n * dot(p_n, r_t);
    const float len2 = dot(r_t, r_t);
    r_b = vec3(0.0);
    if (!(len2 > 1e-30)) return false;
    r_t *= inversesqrt(len2);
    r_b = cross(p_n, r_t);
    if (dot(r_b, (p_e1 * p_d2.x - p_e2 * p_d1.x) * side) < 0.0) r_b = -r_b;
    return true;
}

#endif
