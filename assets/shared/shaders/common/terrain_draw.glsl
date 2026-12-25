#ifndef TERRAIN_DRAW_GLSL
#define TERRAIN_DRAW_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

const uint TERRAIN_MAX_PATCHES = 32768u;

struct TerrainDraw {
    uint index_count;
    uint instance_count;
    uint first_index;
    int vertex_offset;
    uint first_instance;
};

layout(buffer_reference, scalar) buffer TerrainVisibleBuffer {
    TerrainDraw draws[2];
    uint _pad[2];
    uint data[];
};

#endif
