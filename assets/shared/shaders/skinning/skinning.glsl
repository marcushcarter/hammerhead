#ifndef SKINNING_GLSL
#define SKINNING_GLSL

#extension GL_EXT_buffer_reference_uvec2 : require

#include "geometry/geometry.glsl"
#include "geometry/instances.glsl"
#include "common/camera.glsl"
#include "skinning/morph.glsl"

const uint SKIN_CURR = 0u;
const uint SKIN_PREV = 3u;

struct SkinRows {
    vec4 r0;
    vec4 r1;
    vec4 r2;
};

SkinRows skin_blend_from(JointBuffer p_joint_rows, uint p_joint_base, uvec4 p_joints, vec4 p_weights, uint p_frame) {
    SkinRows s;
    s.r0 = vec4(0.0);
    s.r1 = vec4(0.0);
    s.r2 = vec4(0.0);
    for (uint k = 0u; k < 4u; k++) {
        if (p_weights[k] == 0.0) continue;
        const uint row = (p_joint_base + p_joints[k]) * 6u + p_frame;
        s.r0 += p_weights[k] * p_joint_rows.data[row];
        s.r1 += p_weights[k] * p_joint_rows.data[row + 1u];
        s.r2 += p_weights[k] * p_joint_rows.data[row + 2u];
    }
    return s;
}

SkinRows skin_blend(CameraBuffer p_camera, uint p_joint_base, uvec4 p_joints, vec4 p_weights, uint p_frame) {
    JointBuffer b = p_camera.joints;
    return skin_blend_from(b, p_joint_base, p_joints, p_weights, p_frame);
}

SkinRows skin_vertex_rows(CameraBuffer p_camera, GeometryBuffer p_geometry, MeshletStreams p_streams, uint p_local, uint p_joint_base, uint p_frame) {
    uvec4 joints;
    vec4 weights;
    stream_skin(p_geometry, p_streams, p_local, joints, weights);
    return skin_blend(p_camera, p_joint_base, joints, weights, p_frame);
}

vec3 skin_point(SkinRows p_s, vec3 p_p) {
    const vec4 h = vec4(p_p, 1.0);
    return vec3(dot(p_s.r0, h), dot(p_s.r1, h), dot(p_s.r2, h));
}

vec3 skin_direction(SkinRows p_s, vec3 p_d) {
    return vec3(dot(p_s.r0.xyz, p_d), dot(p_s.r1.xyz, p_d), dot(p_s.r2.xyz, p_d));
}

const float SKIN_QUANT_MARGIN = 0.01;
const float SKIN_QUANT_MAX = 65535.0;

struct SkinQuant {
    vec3 lo;
    vec3 extent;
};

SkinQuant skin_quant(SkinInstance p_skin) {
    const float margin = max(p_skin.box_extent.x, max(p_skin.box_extent.y, p_skin.box_extent.z)) * SKIN_QUANT_MARGIN + 1e-4;
    return SkinQuant(p_skin.box_min - margin, max(p_skin.box_extent + 2.0 * margin, vec3(1e-4)));
}

uvec2 skin_encode_position(SkinQuant p_q, vec3 p_p) {
    const uvec3 q = uvec3(clamp(round((p_p - p_q.lo) / p_q.extent * SKIN_QUANT_MAX), vec3(0.0), vec3(SKIN_QUANT_MAX)));
    return uvec2(q.x | (q.y << 16u), q.z);
}

vec3 skin_decode_position(SkinQuant p_q, uvec2 p_w) {
    const vec3 q = vec3(float(p_w.x & 0xFFFFu), float(p_w.x >> 16u), float(p_w.y & 0xFFFFu));
    return p_q.lo + q * (p_q.extent / SKIN_QUANT_MAX);
}

struct SkinRead {
    uint curr;
    uint prev;
    SkinQuant curr_quant;
    SkinQuant prev_quant;
};

bool skin_cache_valid(SkinCacheBuffer p_cache) {
    return !all(equal(uvec2(p_cache), uvec2(0u)));
}

SkinState skin_state(SkinCacheBuffer p_cache, uint p_slot, bool p_prev) {
    return p_cache.states.data[p_slot * 2u + (p_prev ? p_cache.parity ^ 1u : p_cache.parity)];
}

uint skin_cached_lod(SkinCacheBuffer p_cache, SkinInstance p_skin) {
    if (!skin_cache_valid(p_cache) || p_skin.slot == SKIN_SLOT_NONE) return SKIN_SLOT_NONE;
    const SkinState s = skin_state(p_cache, p_skin.slot, false);
    return s.frame == p_cache.frame ? s.lod : SKIN_SLOT_NONE;
}

uint skin_shadow_lod(SkinCacheBuffer p_cache, SkinInstance p_skin) {
    if (!skin_cache_valid(p_cache) || p_skin.slot == SKIN_SLOT_NONE || skin_view_split(p_skin)) return SKIN_SLOT_NONE;
    const SkinState s = skin_state(p_cache, p_skin.slot, false);
    return s.frame == p_cache.frame ? s.shadow_lod : SKIN_SLOT_NONE;
}

bool skin_shadow_box(SkinCacheBuffer p_cache, SkinInstance p_skin, Meshlet p_meshlet, out vec3 r_min, out vec3 r_extent) {
    r_min = vec3(0.0);
    r_extent = vec3(0.0);
    if (skin_shadow_lod(p_cache, p_skin) != p_meshlet.lod) return false;
    const SkinState state = skin_state(p_cache, p_skin.slot, false);
    const SkinQuant quant = SkinQuant(state.lo, state.extent);
    const uint at = p_cache.parity * p_cache.vertex_capacity + p_skin.shadow_box_base + p_meshlet.lod_index * SKIN_BOX_WORDS;
    r_min = skin_decode_position(quant, p_cache.positions.data[at]);
    r_extent = skin_decode_position(quant, p_cache.positions.data[at + 1u]) - r_min;
    return true;
}

bool skin_cache_lookup(SkinCacheBuffer p_cache, SkinInstance p_skin, Meshlet p_meshlet, out SkinRead r_read) {
    if (!skin_cache_valid(p_cache) || p_skin.slot == SKIN_SLOT_NONE) return false;
    const SkinState curr = skin_state(p_cache, p_skin.slot, false);
    if (curr.frame != p_cache.frame || curr.lod != p_meshlet.lod) return false;
    const SkinState prev = skin_state(p_cache, p_skin.slot, true);
    const uint index = p_skin.vertex_base + p_meshlet.vertex_offset;
    r_read.curr = p_cache.parity * p_cache.vertex_capacity + index;
    r_read.prev = (p_cache.parity ^ 1u) * p_cache.vertex_capacity + index;
    r_read.curr_quant = SkinQuant(curr.lo, curr.extent);
    r_read.prev_quant = SkinQuant(prev.lo, prev.extent);
    return true;
}

bool skin_cache_box(SkinCacheBuffer p_cache, SkinInstance p_skin, Meshlet p_meshlet, bool p_prev, out vec3 r_min, out vec3 r_extent) {
    r_min = vec3(0.0);
    r_extent = vec3(0.0);
    if (skin_cached_lod(p_cache, p_skin) != p_meshlet.lod) return false;
    const SkinState state = skin_state(p_cache, p_skin.slot, p_prev);
    const SkinQuant quant = SkinQuant(state.lo, state.extent);
    const uint at = (p_prev ? p_cache.parity ^ 1u : p_cache.parity) * p_cache.vertex_capacity + p_skin.box_base + p_meshlet.lod_index * SKIN_BOX_WORDS;
    r_min = skin_decode_position(quant, p_cache.positions.data[at]);
    r_extent = skin_decode_position(quant, p_cache.positions.data[at + 1u]) - r_min;
    return true;
}

vec3 skin_cache_position(SkinCacheBuffer p_cache, SkinRead p_read, uint p_local) {
    return skin_decode_position(p_read.curr_quant, p_cache.positions.data[p_read.curr + p_local]);
}

vec3 skin_cache_prev_position(SkinCacheBuffer p_cache, SkinRead p_read, uint p_local) {
    return skin_decode_position(p_read.prev_quant, p_cache.positions.data[p_read.prev + p_local]);
}

vec3 skin_cache_normal(SkinCacheBuffer p_cache, SkinRead p_read, uint p_local) {
    return oct_decode_unnormalized(unpackSnorm2x16(p_cache.normals.data[p_read.curr - p_cache.parity * p_cache.vertex_capacity + p_local]));
}

vec3 skin_local_normal(CameraBuffer p_camera, GeometryBuffer p_geometry, uint p_skin_id, uint p_meshlet, MeshletStreams p_streams, uint p_local, vec3 p_bind) {
    const SkinInstance skin = p_camera.skins.data[p_skin_id];
    const Meshlet meshlet = p_geometry.meshlets.data[p_meshlet];
    SkinCacheBuffer cache = p_camera.skin_cache;
    SkinRead read;
    if (skin_cache_lookup(cache, skin, meshlet, read)) return skin_cache_normal(cache, read, p_local);
    vec3 p = vec3(0.0);
    vec3 n = p_bind;
    morph_vertex(p_camera, p_geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_local, SKIN_CURR, p, n);
    return skin_direction(skin_vertex_rows(p_camera, p_geometry, p_streams, p_local, skin_view_base(skin), SKIN_CURR), n);
}

vec3 skin_local_position(CameraBuffer p_camera, GeometryBuffer p_geometry, uint p_skin_id, uint p_meshlet, MeshletStreams p_streams, uint p_local, vec3 p_pos_min, vec3 p_pos_extent, bool p_view) {
    const SkinInstance skin = p_camera.skins.data[p_skin_id];
    SkinCacheBuffer cache = p_camera.skin_cache;
    SkinRead read;
    if ((p_view || !skin_view_split(skin)) && skin_cache_lookup(cache, skin, p_geometry.meshlets.data[p_meshlet], read)) return skin_cache_position(cache, read, p_local);
    const Meshlet meshlet = p_geometry.meshlets.data[p_meshlet];
    if (!p_view && skin_shadow_lod(cache, skin) == meshlet.lod) {
        const SkinState state = skin_state(cache, skin.slot, false);
        return skin_decode_position(SkinQuant(state.lo, state.extent), cache.positions.data[cache.parity * cache.vertex_capacity + skin.shadow_base + meshlet.vertex_offset + p_local]);
    }
    vec3 bind = stream_position(p_geometry, p_streams, p_local, p_pos_min, p_pos_extent);
    vec3 n = vec3(0.0, 0.0, 1.0);
    morph_vertex(p_camera, p_geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_local, SKIN_CURR, bind, n);
    return skin_point(skin_vertex_rows(p_camera, p_geometry, p_streams, p_local, p_view ? skin_view_base(skin) : skin.joint_base, SKIN_CURR), bind);
}

#endif
