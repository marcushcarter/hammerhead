#ifndef VERTEX_STREAMS_GLSL
#define VERTEX_STREAMS_GLSL

#include "geometry/geometry.glsl"

const uint STREAM_NORMAL_BITS = 12u;
const uint STREAM_WEIGHT_BITS = 8u;
const float STREAM_GRID_SCALE = 1.0 / 65535.0;
const float STREAM_NORMAL_SCALE = 2.0 / 4095.0;

uvec3 stream_window(StreamBuffer p_stream, uint p_word) {
    return uvec3(p_stream.data[p_word], p_stream.data[p_word + 1u], p_stream.data[p_word + 2u]);
}

uvec3 attributes_window(GeometryBuffer p_geometry, uint p_word) {
    StreamBuffer b = p_geometry.attributes;
    return stream_window(b, p_word);
}

uint window_bits(uvec3 p_window, uint p_offset, uint p_count) {
    if (p_count == 0u) return 0u;
    const uint i = p_offset >> 5u;
    const uint s = p_offset & 31u;
    const uint lo = i == 0u ? p_window.x : (i == 1u ? p_window.y : p_window.z);
    const uint hi = i == 0u ? p_window.y : p_window.z;
    uint v = lo >> s;
    if (s != 0u) v |= hi << (32u - s);
    return bitfieldExtract(v, 0, int(p_count));
}

MeshletStreams meshlet_streams(GeometryBuffer p_geometry, uint p_meshlet) {
    return p_geometry.meshlet_streams.data[p_meshlet];
}

uint meshlet_vertex_count(MeshletStreams p_streams) {
    return p_streams.pos_lo_z_count >> 16u;
}

vec3 stream_position_from(StreamBuffer p_positions, MeshletStreams p_streams, uint p_local, vec3 p_pos_min, vec3 p_pos_extent) {
    const uint bx = p_streams.bits & 31u;
    const uint by = (p_streams.bits >> 5u) & 31u;
    const uint bz = (p_streams.bits >> 10u) & 31u;
    const uint bit = p_local * (bx + by + bz);
    const uint o = bit & 31u;
    const uvec3 w = stream_window(p_positions, p_streams.position + (bit >> 5u));
    const uvec3 lo = uvec3(p_streams.pos_lo_xy & 0xFFFFu, p_streams.pos_lo_xy >> 16u, p_streams.pos_lo_z_count & 0xFFFFu);
    const uvec3 q = lo + uvec3(window_bits(w, o, bx), window_bits(w, o + bx, by), window_bits(w, o + bx + by, bz));
    return p_pos_min + vec3(q) * STREAM_GRID_SCALE * p_pos_extent;
}

vec3 stream_position(GeometryBuffer p_geometry, MeshletStreams p_streams, uint p_local, vec3 p_pos_min, vec3 p_pos_extent) {
    StreamBuffer b = p_geometry.positions;
    return stream_position_from(b, p_streams, p_local, p_pos_min, p_pos_extent);
}

uint stream_attribute_bit(MeshletStreams p_streams, uint p_local) {
    const uint bu = (p_streams.bits >> 15u) & 31u;
    const uint bv = (p_streams.bits >> 20u) & 31u;
    return p_local * (2u * STREAM_NORMAL_BITS + bu + bv);
}

vec2 stream_normal_oct_from(StreamBuffer p_attributes, MeshletStreams p_streams, uint p_local) {
    const uint bit = stream_attribute_bit(p_streams, p_local);
    const uint o = bit & 31u;
    const uint word = p_streams.attrib + (bit >> 5u);
    const uint x = p_attributes.data[word];
    const uint v = o == 0u ? x : (x >> o) | (p_attributes.data[word + 1u] << (32u - o));
    const uint nx = bitfieldExtract(v, 0, int(STREAM_NORMAL_BITS));
    const uint ny = bitfieldExtract(v, int(STREAM_NORMAL_BITS), int(STREAM_NORMAL_BITS));
    return vec2(nx, ny) * STREAM_NORMAL_SCALE - 1.0;
}

vec2 stream_normal_oct(GeometryBuffer p_geometry, MeshletStreams p_streams, uint p_local) {
    StreamBuffer b = p_geometry.attributes;
    return stream_normal_oct_from(b, p_streams, p_local);
}

vec2 stream_uv(GeometryBuffer p_geometry, MeshletStreams p_streams, uint p_local, vec2 p_uv_min, vec2 p_uv_extent) {
    const uint bu = (p_streams.bits >> 15u) & 31u;
    const uint bv = (p_streams.bits >> 20u) & 31u;
    const uint bit = stream_attribute_bit(p_streams, p_local) + 2u * STREAM_NORMAL_BITS;
    const uint o = bit & 31u;
    const uvec3 w = attributes_window(p_geometry, p_streams.attrib + (bit >> 5u));
    const uvec2 q = uvec2(p_streams.uv_lo & 0xFFFFu, p_streams.uv_lo >> 16u) + uvec2(window_bits(w, o, bu), window_bits(w, o + bu, bv));
    return p_uv_min + vec2(q) * STREAM_GRID_SCALE * p_uv_extent;
}

void stream_skin_from(StreamBuffer p_skin, MeshletStreams p_streams, uint p_local, out uvec4 r_joints, out vec4 r_weights) {
    const uint influences = p_streams.skin_format & 7u;
    const uint joint_bits = (p_streams.skin_format >> 3u) & 15u;
    const uint joint_lo = (p_streams.skin_format >> 8u) & 0xFFu;
    r_joints = uvec4(joint_lo);
    r_weights = vec4(0.0);
    if (influences == 0u) {
        r_weights.x = 1.0;
        return;
    }
    const uint bit = p_local * (influences * joint_bits + (influences - 1u) * STREAM_WEIGHT_BITS);
    const uint o = bit & 31u;
    const uvec3 w = stream_window(p_skin, p_streams.skin + (bit >> 5u));
    for (uint k = 0u; k < influences; k++) r_joints[k] = joint_lo + window_bits(w, o + k * joint_bits, joint_bits);
    const uint weight_bit = o + influences * joint_bits;
    uint rest = 255u;
    for (uint k = 0u; k + 1u < influences; k++) {
        const uint wk = window_bits(w, weight_bit + k * STREAM_WEIGHT_BITS, STREAM_WEIGHT_BITS);
        r_weights[k] = float(wk) / 255.0;
        rest -= wk;
    }
    r_weights[influences - 1u] = float(rest) / 255.0;
}

void stream_skin(GeometryBuffer p_geometry, MeshletStreams p_streams, uint p_local, out uvec4 r_joints, out vec4 r_weights) {
    StreamBuffer b = p_geometry.skin;
    stream_skin_from(b, p_streams, p_local, r_joints, r_weights);
}

#endif
