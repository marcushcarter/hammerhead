#ifndef TRANSLUCENCY_COMMON_GLSL
#define TRANSLUCENCY_COMMON_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "geometry/geometry.glsl"
#include "common/camera.glsl"
#include "lighting/direct_light.glsl"

const uint TRANSLUCENCY_MAX_ITEMS = 256u;
const uint TRANSLUCENCY_BINS = 4u;
const uint TRANSLUCENCY_BIN_MASK = TRANSLUCENCY_BINS - 1u;
const uint TRANSLUCENCY_MAX_PAGES = 4096u;
const uint TRANSLUCENCY_SLOT_SHIFT = 8u;
const uint TRANSLUCENCY_LOCAL_MASK = (1u << TRANSLUCENCY_SLOT_SHIFT) - 1u;
const uint TRANSLUCENCY_ALL_SLOTS = 1u;
const uint TRANSLUCENCY_BINS_SHIFT = 4u;
const uint ALPHA_MASKED = 1u;
const uint ALPHA_BLEND = 2u;

struct TranslucentInstance {
    mat4 model;
    uint mesh;
    uint slot_base;
    uint skin_id;
    uint tint;
    float lod_density;
    float opacity;
    uint flags;
    uint nearest;
};

struct TranslucencyDraw {
    uint index_count;
    uint instance_count;
    uint first_index;
    int vertex_offset;
    uint first_instance;
};

struct TranslucencyRegion {
    uint lod;
    uint index_capacity;
};

layout(buffer_reference, scalar) readonly buffer TranslucentInstanceBuffer { uint count; uint _pad[3]; TranslucentInstance data[]; };
layout(buffer_reference, scalar) buffer TranslucencyListBuffer {
    uint cull_groups[3];
    uint _pad0;
    uint expand_groups[3];
    uint _pad1;
    TranslucencyDraw draws[TRANSLUCENCY_BINS * TRANSLUCENCY_MAX_ITEMS];
    TranslucencyRegion regions[TRANSLUCENCY_MAX_ITEMS];
    uvec2 pages[TRANSLUCENCY_MAX_PAGES];
    uvec2 meshlets[];
};
layout(buffer_reference, scalar) buffer TranslucencyIndexBuffer { uint data[]; };
layout(buffer_reference, scalar) buffer TranslucencyMaterialBuffer { uint data[]; };

uint translucency_item_bins(TranslucentInstance p_item) {
    return (p_item.flags >> TRANSLUCENCY_BINS_SHIFT) & ((1u << TRANSLUCENCY_BINS) - 1u);
}

uint translucency_draw(uint p_bin, uint p_item) {
    return p_bin * TRANSLUCENCY_MAX_ITEMS + p_item;
}

#endif
