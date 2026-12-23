#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "translucency/vertex.glsl"

layout(location = 0) out vec3 v_world;
layout(location = 1) out vec3 v_normal;
layout(location = 2) out vec2 v_uv;
layout(location = 3) flat out uint v_item;

invariant gl_Position;

void main() {
    const uint key = uint(gl_VertexIndex);
    const uvec2 entry = pc.list.meshlets[key >> TRANSLUCENCY_SLOT_SHIFT];
    const uint local = key & TRANSLUCENCY_LOCAL_MASK;
    const TranslucencyItem item = pc.items.data[entry.y];
    const Mesh mesh = pc.geometry.meshes.data[item.mesh];
    const MeshletStreams streams = meshlet_streams(pc.geometry, entry.x);
    const vec4 world = translucency_world(item, mesh, streams, entry.x, local);
    vec3 n = oct_decode(stream_normal_oct(pc.geometry, streams, local));
    if (item.skin_id != SKIN_NONE) n = skin_direction(skin_vertex_rows(pc.camera, pc.geometry, streams, local, skin_view_base(pc.camera.skins.data[item.skin_id]), SKIN_CURR), n);
    const mat3 m = mat3(item.model);
    const mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    v_world = world.xyz;
    v_normal = cofactor * n * (determinant(m) < 0.0 ? -1.0 : 1.0);
    v_uv = stream_uv(pc.geometry, streams, local, mesh.uv_min, mesh.uv_extent);
    v_item = entry.y;
    gl_Position = pc.camera.curr_view_proj * world;
}
