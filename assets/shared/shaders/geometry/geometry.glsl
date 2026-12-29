#ifndef GEOMETRY_GLSL
#define GEOMETRY_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#extension GL_EXT_shader_explicit_arithmetic_types_int8 : require

#include "common/octahedral.glsl"
#include "material/material.glsl"

struct Meshlet {
    uint index_base;
    uint index_count;
    vec4 cull_sphere;
    uint lod;
    uint vertex_offset;
    uint lod_index;
};

struct MeshLod {
    uint meshlet_first;
    uint meshlet_count;
    uint page_first;
    uint page_count;
    float error;
    uint tri_count;
    uint flags;
    uint vertex_count;
};

const uint LOD_FLAG_PROXY = 1u;
const uint LOD_HAIR_PAGES_SHIFT = 8u;
const uint LOD_HAIR_PAGES_BITS = 10u;
const uint LOD_HAIR_NEAR_SHIFT = 18u;
const uint LOD_HAIR_NEAR_BITS = 8u;
const uint LOD_HAIR_FAR_SHIFT = 26u;
const uint LOD_HAIR_FAR_BITS = 6u;

struct Mesh {
    uint meshlet_base;
    uint meshlet_count;
    uint slot_count;
    uint lod_base;
    uint lod_count;
    uint page_base;
    uint page_count;
    uint flags;
    vec3 pos_min, pos_extent;
    vec2 uv_min, uv_extent;
    vec4 bounds_sphere;
    uint sdf;
};

struct MeshletStreams {
    uint position;
    uint attrib;
    uint skin;
    uint pos_lo_xy;
    uint pos_lo_z_count;
    uint uv_lo;
    uint bits;
    uint skin_format;
};

const uint SDF_NONE = 0xFFFFFFFFu;
const uint MESH_FLAG_STREAMED = 1u;
const uint PAGE_ABSENT = 0u;
const uint PAGE_STREAMED = 1u;
const uint PAGE_PERMANENT = 2u;
const uint STREAM_REQUEST_RESIDENT_BIT = 0x80000000u;

layout(buffer_reference, scalar) readonly buffer MeshLodBuffer { MeshLod data[]; };
layout(buffer_reference, scalar) readonly buffer PageMeshletsBuffer { uvec2 data[]; };
layout(buffer_reference, scalar) readonly buffer PageResidentBuffer { uint data[]; };
layout(buffer_reference, scalar) buffer PageStampBuffer { uint data[]; };
layout(buffer_reference, scalar) buffer StreamRequestBuffer { uint count; uint _pad; uvec2 data[]; };
layout(buffer_reference, scalar) buffer TextureRequestBuffer { uint data[]; };
layout(buffer_reference, scalar) readonly buffer TriSlotBuffer { uint data[]; };
layout(buffer_reference, scalar) readonly buffer SlotTableBuffer { uint data[]; };
layout(buffer_reference, scalar) readonly buffer MeshletBuffer { Meshlet data[]; };
layout(buffer_reference, scalar) readonly buffer MeshBuffer { Mesh data[]; };
layout(buffer_reference, scalar) readonly buffer UintBuffer { uint data[]; };
layout(buffer_reference, scalar) buffer StreamBuffer { uint data[]; };
layout(buffer_reference, scalar, buffer_reference_align = 16) readonly buffer MeshletStreamsBuffer { MeshletStreams data[]; };
layout(buffer_reference, scalar) readonly buffer MeshletBoundsBuffer { uvec4 data[]; };

const uint LOCAL_TRI_SLOT_OVERFLOW = 255u;
const uint MESHLET_SLOT_MIXED = 0xFFFFFFFFu;

const uint SLOT_BIN_SHIFT = 29u;
const uint SLOT_MATERIAL_MASK = (1u << SLOT_BIN_SHIFT) - 1u;

layout(buffer_reference, scalar) readonly buffer GeometryBuffer {
    TriSlotBuffer tri_slots;
    SlotTableBuffer slot_table;
    MeshletBuffer meshlets;
    MeshLodBuffer lods;
    StreamBuffer skin;
    MeshBuffer meshes;
    MeshletStreamsBuffer meshlet_streams;
    UintBuffer local_triangles;
    StreamBuffer positions;
    StreamBuffer attributes;
    MaterialBuffer materials;
    UintBuffer meshlet_slots;
    MeshletBoundsBuffer meshlet_bounds;
    UintBuffer meshlet_cones;
    PageMeshletsBuffer page_meshlets;
    PageResidentBuffer page_resident;
    PageStampBuffer page_stamp;
    StreamRequestBuffer stream_requests;
    uint stream_frame;
    uint stream_request_capacity;
    UintBuffer sdfs;
    UintBuffer morphs;
    TextureRequestBuffer texture_requests;
};

uint slot_material(uint p_entry) { return p_entry & SLOT_MATERIAL_MASK; }
uint slot_bin(uint p_entry) { return p_entry >> SLOT_BIN_SHIFT; }

uint geometry_tri_slot(GeometryBuffer p_geometry, uint p_tri_index, uint p_lt) {
    const uint slot = p_lt >> 24u;
    return slot == LOCAL_TRI_SLOT_OVERFLOW ? p_geometry.tri_slots.data[p_tri_index] : slot;
}

uint geometry_slot_entry(GeometryBuffer p_geometry, uint p_slot_base, uint p_slot) {
    return p_slot_base == 0u ? 0u : p_geometry.slot_table.data[p_slot_base + p_slot];
}

#include "geometry/vertex_streams.glsl"
#include "geometry/meshlet_bounds.glsl"

#endif
