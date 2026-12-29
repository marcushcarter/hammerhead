#ifndef RESOLVE_SURFACE_GLSL
#define RESOLVE_SURFACE_GLSL

const float DEFAULT_ROUGHNESS = 0.5;

struct Surface {
    vec3 normal;
    vec2 motion;
    vec3 albedo;
    float roughness;
    float metallic;
    float ao;
    uint bits;
    vec3 emissive;
    float model_value;
    uint custom;
};

void surface_defaults(out Surface r_s, float p_roughness) {
    r_s.normal = vec3(0.0, 1.0, 0.0);
    r_s.motion = vec2(0.0);
    r_s.albedo = vec3(1.0);
    r_s.roughness = p_roughness;
    r_s.metallic = 0.0;
    r_s.ao = 1.0;
    r_s.bits = 0u;
    r_s.emissive = vec3(0.0);
    r_s.model_value = 0.0;
    r_s.custom = 0u;
}

bool g_request_textures = false;

void request_texture(uint p_tex, vec2 p_dx, vec2 p_dy) {
    if (!g_request_textures || p_tex == TEXTURE_NONE) return;
    texture_request(pc.geometry, p_tex, textureSize(u_textures[nonuniformEXT(p_tex)], 0), p_dx * pc.mip_scale, p_dy * pc.mip_scale);
}

vec4 sample_grad(uint p_tex, vec2 p_uv, vec2 p_dx, vec2 p_dy) {
    request_texture(p_tex, p_dx, p_dy);
    return textureGrad(sampler2D(u_textures[nonuniformEXT(p_tex)], u_samplers[pc.sampler_index]), p_uv, p_dx * pc.mip_scale, p_dy * pc.mip_scale);
}

float sample_channel(uint p_tex, uint p_channel, vec2 p_uv, vec2 p_dx, vec2 p_dy, inout uint r_cached_tex, inout vec4 r_cached) {
    if (p_tex != r_cached_tex) {
        r_cached = sample_grad(p_tex, p_uv, p_dx, p_dy);
        r_cached_tex = p_tex;
    }
    return r_cached[p_channel];
}

const float SPEC_AA_VARIANCE = 0.25;
const float SPEC_AA_MAX = 0.18;

float spec_aa_roughness(float p_roughness, vec3 p_dndx, vec3 p_dndy) {
    const float kernel = min(2.0 * SPEC_AA_VARIANCE * (dot(p_dndx, p_dndx) + dot(p_dndy, p_dndy)), SPEC_AA_MAX);
    const float a2 = p_roughness * p_roughness * p_roughness * p_roughness;
    return sqrt(sqrt(clamp(a2 + kernel, 0.0, 1.0)));
}

#endif
