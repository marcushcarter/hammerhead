#ifndef TRANSLUCENCY_VERTEX_GLSL
#define TRANSLUCENCY_VERTEX_GLSL

#include "translucency/draw.glsl"
#include "skinning/skinning.glsl"

vec4 translucency_world(TranslucentInstance p_item, Mesh p_mesh, MeshletStreams p_streams, uint p_meshlet, uint p_local) {
    vec3 p;
    if (p_item.skin_id != SKIN_NONE) p = skin_local_position(pc.camera, pc.geometry, p_item.skin_id, p_meshlet, p_streams, p_local, p_mesh.pos_min, p_mesh.pos_extent, true);
    else p = stream_position(pc.geometry, p_streams, p_local, p_mesh.pos_min, p_mesh.pos_extent);
    return p_item.model * vec4(p, 1.0);
}

#endif
