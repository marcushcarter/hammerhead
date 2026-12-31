#ifndef PREVIEW_SURFACE_GLSL
#define PREVIEW_SURFACE_GLSL

#include "material/eye_surface.glsl"
#include "material/hair_surface.glsl"

uint g_random = 0u;
uint g_pixel = 0u;
uint g_sample = 0u;
uint g_dimension = 0u;

uint hash(uint p_v) {
    uint v = p_v * 747796405u + 2891336453u;
    v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (v >> 22u) ^ v;
}

float random_loose() {
    g_random = hash(g_random);
    return float(g_random >> 8u) * (1.0 / 16777216.0);
}

uint scramble(uint p_v, uint p_seed) {
    uint x = bitfieldReverse(p_v);
    x ^= x * 0x3d20adeau;
    x += p_seed;
    x *= (p_seed >> 16u) | 1u;
    x ^= x * 0x05526c56u;
    x ^= x * 0x53a22864u;
    return bitfieldReverse(x);
}

vec2 random2() {
    const uint seed = hash(g_pixel + hash(g_dimension++));
    const uint index = scramble(g_sample, seed);
    uint y = 0u;
    for (uint i = index, v = 1u << 31u; i != 0u; i >>= 1u, v ^= v >> 1u) if ((i & 1u) != 0u) y ^= v;
    const uvec2 bits = uvec2(scramble(bitfieldReverse(index), hash(seed ^ 0x9e3779b9u)), scramble(y, hash(seed ^ 0x7f4a7c15u)));
    return vec2(bits >> 8u) * (1.0 / 16777216.0);
}

const uint NONE = 0xFFFFFFFFu;
const float FAR = 1e9;
const uint STACK_SIZE = 32u;
const uint ALPHA_MASKED = 1u;
const uint ALPHA_BLEND = 2u;

struct Hit {
    float t;
    uint tri;
    vec2 bary;
    bool back;
};

vec2 hit_uv(uint p_tri, vec2 p_bary) {
    return pc.attributes.data[p_tri].uvs[0] * (1.0 - p_bary.x - p_bary.y) + pc.attributes.data[p_tri].uvs[1] * p_bary.x + pc.attributes.data[p_tri].uvs[2] * p_bary.y;
}

bool mask_open(uint p_tri, vec2 p_bary) {
    if (material_alpha_mode(g_material) != ALPHA_MASKED || g_material.mask_tex == TEXTURE_NONE) return false;
    const float alpha = sample_uv(g_material.mask_tex, hit_uv(p_tri, p_bary))[material_mask_channel(g_material)];
    if (material_model(g_material) != MODEL_HAIR) return alpha < g_material.alpha_cutoff;
    return hair_coverage(g_material, alpha) < random_loose();
}

float blend_coverage(vec2 p_uv) {
    return g_material.mask_tex == TEXTURE_NONE ? 1.0 : sample_uv(g_material.mask_tex, p_uv)[material_mask_channel(g_material)];
}

float blend_opacity() { return unpackUnorm4x8(g_material.color).a; }

float box_entry(Node p_node, vec3 p_origin, vec3 p_inverse, float p_far) {
    const vec3 a = (p_node.lo - p_origin) * p_inverse;
    const vec3 b = (p_node.hi - p_origin) * p_inverse;
    const vec3 lo = min(a, b);
    const vec3 hi = max(a, b);
    const float near = max(max(lo.x, lo.y), max(lo.z, 0.0));
    const float far = min(min(hi.x, hi.y), min(hi.z, p_far));
    return near <= far ? near : FAR;
}

const uint TRACE_CLOSEST = 0u;
const uint TRACE_SOLID = 1u;
const uint TRACE_SHADOW = 2u;

float trace_shape(vec3 p_origin, vec3 p_direction, float p_far, uint p_mode, out Hit r_hit) {
    r_hit = Hit(p_far, NONE, vec2(0.0), false);
    const vec3 inverse = 1.0 / mix(p_direction, vec3(1e-9), lessThan(abs(p_direction), vec3(1e-9)));
    const bool blended = material_alpha_mode(g_material) == ALPHA_BLEND;
    const bool cull = !material_two_sided(g_material);
    float light = 1.0;
    uint stack[STACK_SIZE];
    uint top = 0u;
    uint index = 0u;
    if (box_entry(pc.nodes.data[0], p_origin, inverse, p_far) == FAR) return light;
    while (true) {
        const Node node = pc.nodes.data[index];
        if (node.count == 0u) {
            uint near = index + 1u;
            uint far = node.next;
            float near_t = box_entry(pc.nodes.data[near], p_origin, inverse, r_hit.t);
            float far_t = box_entry(pc.nodes.data[far], p_origin, inverse, r_hit.t);
            if (far_t < near_t) {
                const uint i = near;
                near = far;
                far = i;
                const float t = near_t;
                near_t = far_t;
                far_t = t;
            }
            if (near_t < FAR) {
                if (far_t < FAR && top < STACK_SIZE) stack[top++] = far;
                index = near;
                continue;
            }
        } else {
            for (uint i = node.next; i < node.next + node.count; i++) {
                const Triangle tri = pc.triangles.data[i];
                const vec3 p = cross(p_direction, tri.edge2);
                const float det = dot(tri.edge1, p);
                if (abs(det) < 1e-14) continue;
                const float inv = 1.0 / det;
                const vec3 s = p_origin - tri.origin;
                const float u = dot(s, p) * inv;
                if (u < 0.0 || u > 1.0) continue;
                const vec3 q = cross(s, tri.edge1);
                const float v = dot(p_direction, q) * inv;
                if (v < 0.0 || u + v > 1.0) continue;
                const float t = dot(tri.edge2, q) * inv;
                if (t <= 0.0 || t >= r_hit.t) continue;
                const bool back = det < 0.0;
                if (p_mode != TRACE_SOLID && pc.attributes.data[i].slot == 0u) {
                    if (p_mode == TRACE_CLOSEST && back && cull) continue;
                    if (mask_open(i, vec2(u, v))) continue;
                    if (p_mode == TRACE_SHADOW) {
                        if (material_has(g_material, MATERIAL_FLAG_NO_SHADOW)) continue;
                        if (blended) {
                            light *= 1.0 - blend_opacity() * blend_coverage(hit_uv(i, vec2(u, v)));
                            continue;
                        }
                    }
                }
                if (p_mode == TRACE_SHADOW) return 0.0;
                r_hit = Hit(t, i, vec2(u, v), back);
            }
        }
        if (top == 0u || light <= 0.0) break;
        index = stack[--top];
    }
    return light;
}

float visibility(vec3 p_origin, vec3 p_direction, float p_far) {
    if (p_origin.y < 0.0 || (p_direction.y < 0.0 && -p_origin.y / p_direction.y < p_far)) return 0.0;
    Hit hit;
    return trace_shape(p_origin, p_direction, p_far, TRACE_SHADOW, hit);
}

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
