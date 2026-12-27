#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_samplerless_texture_functions : require

#include "translucency/surface.glsl"
#include "common/texture_request.glsl"
#include "common/color.glsl"
#include "common/sky.glsl"
#include "common/brdf.glsl"

layout(set = 0, binding = 2) uniform samplerShadow u_shadow_samplers[];

#include "lighting/sun_shadow.glsl"

layout(early_fragment_tests) in;

layout(location = 0) in vec3 v_world;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec2 v_uv;
layout(location = 3) flat in uint v_item;
layout(location = 0) out vec4 o_color;

const float HDR_MAX = 60000.0;
const vec3 DEV_SKY = vec3(1.1, 1.15, 1.25);
const vec3 DEV_GROUND = vec3(0.45);

void request_texture(uint p_tex, vec2 p_dx, vec2 p_dy) {
    if (p_tex == TEXTURE_NONE) return;
    texture_request(pc.geometry, p_tex, textureSize(u_textures[nonuniformEXT(p_tex)], 0), p_dx, p_dy);
}

vec4 surface_sample(uint p_tex) {
    return texture(sampler2D(u_textures[nonuniformEXT(p_tex)], u_samplers[pc.sampler_index]), v_uv);
}

void main() {
    const Material m = translucency_material(v_item);
    const float coverage = translucency_coverage(m, v_uv);

    const TranslucentInstance item = pc.items.data[v_item];
    const vec4 base = unpackUnorm4x8(m.color);
    const vec4 tint = unpackUnorm4x8(item.tint);
    vec3 albedo = vec3(1.0);
    if (pc.dev == 0u) {
        albedo = srgb_to_linear(base.rgb) * srgb_to_linear(tint.rgb);
        if (m.base_tex != TEXTURE_NONE) albedo *= surface_sample(m.base_tex).rgb;
    }
    float roughness = material_roughness(m);
    float metallic = material_metallic(m);
    float ao = 1.0;
    if (m.roughness_tex != TEXTURE_NONE) roughness *= surface_sample(m.roughness_tex)[material_roughness_channel(m)];
    if (m.metallic_tex != TEXTURE_NONE) metallic *= surface_sample(m.metallic_tex)[material_metallic_channel(m)];
    if (m.ao_tex != TEXTURE_NONE) ao = mix(1.0, surface_sample(m.ao_tex)[material_ao_channel(m)], material_ao_scale(m));
    const float fade = coverage * tint.a * item.opacity;
    const float alpha = material_alpha_mode(m) == ALPHA_BLEND ? base.a : 1.0;

    const vec3 to_eye = pc.camera.position.xyz - v_world;
    const float view_distance = length(to_eye);
    const vec3 v = to_eye / max(view_distance, 1e-6);
    vec3 n = dot(v_normal, v_normal) > 1e-20 ? normalize(v_normal) : v;
    const vec3 vertex_n = n;
    const vec3 dx = dFdx(v_world);
    const vec3 dy = dFdy(v_world);
    const vec2 uv_dx = dFdx(v_uv);
    const vec2 uv_dy = dFdy(v_uv);
    if (texture_request_pixel(uvec2(gl_FragCoord.xy), pc.geometry.stream_frame)) {
        request_texture(m.mask_tex, uv_dx, uv_dy);
        request_texture(m.base_tex, uv_dx, uv_dy);
        request_texture(m.roughness_tex, uv_dx, uv_dy);
        request_texture(m.metallic_tex, uv_dx, uv_dy);
        request_texture(m.ao_tex, uv_dx, uv_dy);
        request_texture(m.normal_tex, uv_dx, uv_dy);
    }
    if (m.normal_tex != TEXTURE_NONE) {
        const vec2 bump = surface_sample(m.normal_tex).rg;
        vec3 t, bt;
        if (pc.dev == 0u && material_tangents(dx, dy, uv_dx, uv_dy, n, t, bt)) n = material_normal(bump, material_normal_scale(m), t, bt, n);
    }
    if (dot(vertex_n, v) < 0.0 && gl_FrontFacing) n = -n;
    const vec3 l = -pc.direct_light.direction;
    const float n_dot_l = clamp(dot(n, l), 0.0, 1.0);

    vec3 sun = vec3(0.0);
    if (n_dot_l > 0.0) {
        const float lit = all(equal(pc.shadows, uvec2(0u))) ? 1.0 : sun_visibility(SunShadowBuffer(pc.shadows), pc.direct_light, v_world, n, 0u);
        sun = pc.direct_light.illuminance * (n_dot_l * lit);
    }

    vec3 body;
    vec3 gloss = vec3(0.0);
    if (pc.dev != 0u) {
        body = sun / BRDF_PI + mix(DEV_GROUND, DEV_SKY, n.y * 0.5 + 0.5);
    } else {
        const vec3 f0 = brdf_f0(albedo, metallic);
        const float n_dot_v = max(dot(n, v), 1e-4);
        body = albedo * (1.0 - metallic) * (sun / BRDF_PI + sky_ambient(pc.direct_light, n) * ao);
        gloss = brdf_specular(n, v, l, f0, brdf_alpha(roughness, pc.direct_light.angular_radius)) * sun;
        if (pc.reflections != 0u) gloss += brdf_env(f0, roughness, n_dot_v) * sky_specular(pc.direct_light, reflect(-v, n), roughness) * brdf_specular_occlusion(n_dot_v, ao, roughness);
    }

    const float exposure = pc.camera.pre_exposure;
    const vec3 color = (body * alpha + gloss) * exposure;
    o_color = vec4(min(color, vec3(HDR_MAX)) * fade, alpha * fade);
}
