#ifndef TRACE_GLSL
#define TRACE_GLSL

#include "editor/preview/random.glsl"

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

#endif
