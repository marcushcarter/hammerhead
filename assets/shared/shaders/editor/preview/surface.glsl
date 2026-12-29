#ifndef SURFACE_GLSL
#define SURFACE_GLSL

#include "material/eye_surface.glsl"
#include "material/hair_surface.glsl"
#include "editor/preview/trace.glsl"

const float TILE_SIZE = 0.1 / 0.28;
const vec3 TILE_LIGHT = vec3(0.13287);
const vec3 TILE_DARK = vec3(0.0331);
const vec3 BASE_COLOR = vec3(0.18);

struct Surface {
    vec3 position;
    vec3 facet;
    vec3 normal;
    vec3 body;
    vec3 axis;
    vec3 albedo;
    vec3 through;
    float roughness;
    float metallic;
    float ao;
    float value;
    float extra;
    float opacity;
    float diffuse_scale;
    float specular_scale;
    float fiber;
    uint model;
};

Surface surface_plain(vec3 p_position, vec3 p_normal, vec3 p_albedo, float p_roughness) {
    return Surface(p_position, p_normal, p_normal, p_normal, p_normal, p_albedo, vec3(0.0), p_roughness, 0.0, 1.0, 1.0, 0.0, 1.0, 1.0, 1.0, 0.0, MODEL_DEFAULT_LIT);
}

Surface surface_floor(vec3 p_position) {
    const ivec2 tile = ivec2(floor(p_position.xz / TILE_SIZE));
    return surface_plain(p_position, vec3(0.0, 1.0, 0.0), ((tile.x + tile.y) & 1) == 0 ? TILE_LIGHT : TILE_DARK, 1.0);
}

Surface surface_shape(Hit p_hit, vec3 p_position, vec3 p_direction) {
    const Triangle tri = pc.triangles.data[p_hit.tri];
    const Attributes a = pc.attributes.data[p_hit.tri];
    const vec3 facet = normalize(cross(tri.edge1, tri.edge2)) * (p_hit.back ? -1.0 : 1.0);
    const vec3 smooth_n = normalize(a.normals[0] * (1.0 - p_hit.bary.x - p_hit.bary.y) + a.normals[1] * p_hit.bary.x + a.normals[2] * p_hit.bary.y);
    const vec3 side = p_hit.back ? -smooth_n : smooth_n;
    Surface s = surface_plain(p_position, side, BASE_COLOR, 0.5);
    s.facet = facet;
    if (a.slot != 0u) return s;

    const Material m = g_material;
    const vec2 d1 = a.uvs[1] - a.uvs[0];
    const vec2 d2 = a.uvs[2] - a.uvs[0];
    const vec2 uv = a.uvs[0] + d1 * p_hit.bary.x + d2 * p_hit.bary.y;
    s.model = material_model(m);
    s.albedo = s.model == MODEL_EYE ? vec3(1.0) : srgb_to_linear(unpackUnorm4x8(m.color).rgb);
    s.roughness = material_roughness(m);
    s.metallic = material_metallic(m);
    if (material_alpha_mode(m) == ALPHA_BLEND) s.opacity = blend_opacity();

    vec4 flow = vec4(0.5, 1.0, 0.5, 1.0);
    float tilt = 0.5;
    if (s.model == MODEL_HAIR) s.ao = HAIR_PLAIN_OPEN;
    if (s.model == MODEL_EYE) {
        const EyeSurface eye = eye_surface(m, EyeTriangle(a.uvs[0], a.uvs[1], a.uvs[2], tri.edge1, tri.edge2), uv, vec2(0.0), vec2(0.0), p_direction, side);
        s.albedo = eye.albedo;
        s.normal = eye.normal;
        s.fiber = eye.fiber;
        s.roughness = eye.roughness;
        s.ao = eye.ao;
        s.metallic = 0.0;
        s.extra = unpackUnorm4x8(m.model_extra).x;
        s.axis = gbuffer_unpack_custom(eye.custom, s.value);
        s.value *= GB_EYE_RADIUS_MAX;
        s.body = eye_body(eye.normal, s.axis, s.value);
    } else if (s.model == MODEL_HAIR && m.model_data != TEXTURE_NONE) {
        flow = sample_uv(m.model_data, uv);
        const HairSample hair = hair_sample(m, flow, material_has(m, MATERIAL_FLAG_HAIR_STRIPS) ? sample_uv(m.base_tex, uv).rgb : vec3(1.0));
        s.albedo *= hair.color;
        s.ao = hair.open;
        tilt = hair.tilt;
    } else if (m.base_tex != TEXTURE_NONE) {
        s.albedo *= sample_uv(m.base_tex, uv).rgb;
    }
    if (s.model == MODEL_SKIN) {
        const vec4 skin = m.skin_tex != TEXTURE_NONE ? skin_map(sample_uv(m.skin_tex, uv), m.skin_params) : SKIN_PLAIN;
        s.albedo = skin_pigment(s.albedo, skin, m.skin_params);
        s.roughness = min(s.roughness * skin_shine(skin, m.skin_params), 1.0);
    }
    if (m.roughness_tex != TEXTURE_NONE) s.roughness *= sample_uv(m.roughness_tex, uv)[material_roughness_channel(m)];
    if (m.metallic_tex != TEXTURE_NONE && s.model != MODEL_SKIN) s.metallic *= sample_uv(m.metallic_tex, uv)[material_metallic_channel(m)];
    if (m.ao_tex != TEXTURE_NONE) s.ao *= mix(1.0, sample_uv(m.ao_tex, uv)[material_ao_channel(m)], material_ao_scale(m));
    if (s.model == MODEL_FOLIAGE) {
        const vec4 tint = unpackUnorm4x8(m.model_color);
        s.through = srgb_to_linear(tint.rgb) * tint.a * s.albedo;
        if (m.model_data != TEXTURE_NONE) s.through *= sample_uv(m.model_data, uv)[m.model_params & 0x3u];
    }

    vec3 t, b;
    const bool tangents = material_tangents(tri.edge1, tri.edge2, d1, d2, smooth_n, t, b);
    if (s.model == MODEL_HAIR) {
        const vec4 params = unpackUnorm4x8(m.model_params);
        vec2 direction = hair_flow_direction(flow);
        float strength = 1.0;
        if (m.model_color != TEXTURE_NONE) {
            const vec4 anisotropy = sample_uv(m.model_color, uv);
            direction = hair_anisotropy_direction(anisotropy);
            strength = anisotropy.b;
        }
        s.roughness = hair_anisotropy_roughness(m, strength, s.roughness);
        s.axis = tangents ? hair_tangent(direction, tilt, side, t, b) : normalize(cross(side, abs(side.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
        s.value = flow.z;
        s.metallic = params.z;
        s.extra = params.w;
    }
    if (tangents && m.normal_tex != TEXTURE_NONE && s.model != MODEL_EYE) {
        const vec4 bump = sample_uv(m.normal_tex, uv);
        const float scale = material_normal_scale(m);
        const vec3 mapped = material_normal(bump.rg, scale, t, b, smooth_n);
        s.normal = p_hit.back ? -mapped : mapped;
        if (s.model == MODEL_SKIN) {
            const vec3 soft = material_normal(bump.rg, scale * SKIN_DIFFUSE_NORMAL, t, b, smooth_n);
            s.body = p_hit.back ? -soft : soft;
            s.value = bump.a;
        }
    }
    if (s.model == MODEL_SKIN) {
        const vec4 params = unpackUnorm4x8(m.model_params);
        s.extra = params.x;
        s.metallic = params.y;
    }
    const float facing = dot(s.normal, -p_direction);
    if (facing < 0.02) s.normal = normalize(s.normal - p_direction * (0.02 - facing));
    if (s.model != MODEL_SKIN && s.model != MODEL_EYE) s.body = s.normal;
    return s;
}

#endif
