#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "translucency/vertex.glsl"

invariant gl_Position;

void main() {
    const uint key = uint(gl_VertexIndex);
    const uvec2 entry = pc.list.meshlets[key >> TRANSLUCENCY_SLOT_SHIFT];
    const TranslucentInstance item = pc.items.data[entry.y];
    const MeshletStreams streams = meshlet_streams(pc.geometry, entry.x);
    const vec4 world = translucency_world(item, pc.geometry.meshes.data[item.mesh], streams, entry.x, key & TRANSLUCENCY_LOCAL_MASK);
    gl_Position = pc.camera.curr_view_proj * world;
}
