#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_samplerless_texture_functions : require

#include "translucency/surface.glsl"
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
const float ROUGHNESS = 0.5;
const vec3 DEV_SKY = vec3(1.1, 1.15, 1.25);
const vec3 DEV_GROUND = vec3(0.45);

void main() {
    const Material m = translucency_material(v_item);
    const float coverage = translucency_coverage(m, v_uv);

    const TranslucencyItem item = pc.items.data[v_item];
    const vec4 base = unpackUnorm4x8(m.color);
    const vec4 tint = unpackUnorm4x8(item.tint);
    vec3 albedo = vec3(1.0);
    if (pc.dev == 0u) {
        albedo = srgb_to_linear(base.rgb) * srgb_to_linear(tint.rgb);
        if (m.base_tex != TEXTURE_NONE) albedo *= texture(sampler2D(u_textures[nonuniformEXT(m.base_tex)], u_samplers[pc.sampler_index]), v_uv).rgb;
    }
    const float fade = coverage * tint.a * item.opacity;
    const float alpha = material_alpha_mode(m) == ALPHA_BLEND ? base.a : 1.0;

    const vec3 to_eye = pc.camera.position.xyz - v_world;
    const float view_distance = length(to_eye);
    const vec3 v = to_eye / max(view_distance, 1e-6);
    vec3 n = dot(v_normal, v_normal) > 1e-20 ? normalize(v_normal) : v;
    if (dot(n, v) < 0.0 && gl_FrontFacing) n = -n;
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
        body = albedo * (sun / BRDF_PI + sky_ambient(pc.direct_light, n));
        gloss = brdf_specular(n, v, l, BRDF_DIELECTRIC_F0, brdf_alpha(ROUGHNESS, pc.direct_light.angular_radius)) * sun;
        if (pc.reflections != 0u) gloss += brdf_env(BRDF_DIELECTRIC_F0, ROUGHNESS, max(dot(n, v), 1e-4)) * sky_specular(pc.direct_light, reflect(-v, n), ROUGHNESS);
    }

    const float exposure = pc.camera.pre_exposure;
    vec3 color = (body * alpha + gloss) * exposure;
    if (pc.dev == 0u) {
        const vec2 uv = gl_FragCoord.xy / vec2(textureSize(u_textures[pc.depth_index], 0));
        const vec4 air = sky_aerial(pc.direct_light, uv, view_distance);
        color = color * air.a + air.rgb * (exposure * alpha);
    }
    o_color = vec4(min(color, vec3(HDR_MAX)) * fade, alpha * fade);
}
