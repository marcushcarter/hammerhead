#ifndef RESOLVE_OBJECT_GLSL
#define RESOLVE_OBJECT_GLSL

struct Object {
    vec3 m0;
    vec3 m1;
    vec3 m2;
    vec3 m3;
    vec3 c0;
    vec3 c1;
    vec3 c2;
    vec3 pos_min;
    vec3 pos_extent;
    vec2 uv_min;
    vec2 uv_extent;
    uint transform_id;
    uint slot_base;
    uint slot_count;
    uint mesh_id;
    uint skin_id;
};

struct Triangle {
    vec3 l0;
    vec3 l1;
    vec3 l2;
    vec3 n0;
    vec3 n1;
    vec3 n2;
    uint slot;
};

Object load_object(uint p_inst) {
    Object o;
    const uint mesh_id = pc.instances.data[p_inst].mesh_id;
    o.transform_id = pc.instances.data[p_inst].transform_id;
    o.slot_base = pc.instances.data[p_inst].slot_base;
    o.mesh_id = mesh_id;
    o.skin_id = pc.instances.data[p_inst].skin_id;
    const mat4 mtx = pc.transforms.data[o.transform_id].curr_mtx;
    o.m0 = mtx[0].xyz;
    o.m1 = mtx[1].xyz;
    o.m2 = mtx[2].xyz;
    o.m3 = mtx[3].xyz;
    o.c0 = cross(o.m1, o.m2);
    o.c1 = cross(o.m2, o.m0);
    o.c2 = cross(o.m0, o.m1);
    o.pos_min = pc.geometry.meshes.data[mesh_id].pos_min;
    o.pos_extent = pc.geometry.meshes.data[mesh_id].pos_extent;
    o.uv_min = pc.geometry.meshes.data[mesh_id].uv_min;
    o.uv_extent = pc.geometry.meshes.data[mesh_id].uv_extent;
    o.slot_count = pc.geometry.meshes.data[mesh_id].slot_count;
    return o;
}

uvec3 load_triangle_locals(uint p_meshlet, uint p_tri, out uint r_slot) {
    const uint tri_index = pc.geometry.meshlets.data[p_meshlet].index_base / 3u + p_tri;
    const uint lt = pc.geometry.local_triangles.data[tri_index];
    r_slot = lt >> 24u;
    if (r_slot == LOCAL_TRI_SLOT_OVERFLOW) r_slot = pc.geometry.tri_slots.data[tri_index];
    return uvec3(lt & 0xFFu, (lt >> 8u) & 0xFFu, (lt >> 16u) & 0xFFu);
}

vec3 object_to_world_rel(Object p_o, vec3 p_cam, vec3 p_local) {
    return p_o.m0 * p_local.x + p_o.m1 * p_local.y + p_o.m2 * p_local.z + (p_o.m3 - p_cam);
}

void load_mesh_vertices(Object p_o, uint p_meshlet, uvec3 p_locals, MeshletStreams p_streams, bool p_motion, inout Triangle r_tri, out vec3 r_prev0, out vec3 r_prev1, out vec3 r_prev2) {
    SkinCacheBuffer cache = pc.camera.skin_cache;
    SkinRead read;
    if (p_o.skin_id != SKIN_NONE && skin_cache_lookup(cache, pc.camera.skins.data[p_o.skin_id], pc.geometry.meshlets.data[p_meshlet], read)) {
        r_tri.l0 = skin_cache_position(cache, read, p_locals.x);
        r_tri.l1 = skin_cache_position(cache, read, p_locals.y);
        r_tri.l2 = skin_cache_position(cache, read, p_locals.z);
        r_tri.n0 = skin_cache_normal(cache, read, p_locals.x);
        r_tri.n1 = skin_cache_normal(cache, read, p_locals.y);
        r_tri.n2 = skin_cache_normal(cache, read, p_locals.z);
        r_prev0 = r_tri.l0;
        r_prev1 = r_tri.l1;
        r_prev2 = r_tri.l2;
        if (p_motion) {
            r_prev0 = skin_cache_prev_position(cache, read, p_locals.x);
            r_prev1 = skin_cache_prev_position(cache, read, p_locals.y);
            r_prev2 = skin_cache_prev_position(cache, read, p_locals.z);
        }
    } else {
        r_tri.l0 = stream_position(pc.geometry, p_streams, p_locals.x, p_o.pos_min, p_o.pos_extent);
        r_tri.l1 = stream_position(pc.geometry, p_streams, p_locals.y, p_o.pos_min, p_o.pos_extent);
        r_tri.l2 = stream_position(pc.geometry, p_streams, p_locals.z, p_o.pos_min, p_o.pos_extent);
        r_tri.n0 = oct_decode_unnormalized(stream_normal_oct(pc.geometry, p_streams, p_locals.x));
        r_tri.n1 = oct_decode_unnormalized(stream_normal_oct(pc.geometry, p_streams, p_locals.y));
        r_tri.n2 = oct_decode_unnormalized(stream_normal_oct(pc.geometry, p_streams, p_locals.z));
        r_prev0 = r_tri.l0;
        r_prev1 = r_tri.l1;
        r_prev2 = r_tri.l2;
        if (SKIN_FALLBACK && p_o.skin_id != SKIN_NONE) {
            const SkinInstance skin = pc.camera.skins.data[p_o.skin_id];
            const Meshlet meshlet = pc.geometry.meshlets.data[p_meshlet];
            const uint joint_base = skin_view_base(skin);
            if (p_motion) {
                vec3 unused = r_tri.n0;
                morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.x, SKIN_PREV, r_prev0, unused);
                morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.y, SKIN_PREV, r_prev1, unused);
                morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.z, SKIN_PREV, r_prev2, unused);
            }
            morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.x, SKIN_CURR, r_tri.l0, r_tri.n0);
            morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.y, SKIN_CURR, r_tri.l1, r_tri.n1);
            morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.z, SKIN_CURR, r_tri.l2, r_tri.n2);
            const SkinRows k0 = skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.x, joint_base, SKIN_CURR);
            const SkinRows k1 = skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.y, joint_base, SKIN_CURR);
            const SkinRows k2 = skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.z, joint_base, SKIN_CURR);
            if (p_motion) {
                r_prev0 = skin_point(skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.x, joint_base, SKIN_PREV), r_prev0);
                r_prev1 = skin_point(skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.y, joint_base, SKIN_PREV), r_prev1);
                r_prev2 = skin_point(skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.z, joint_base, SKIN_PREV), r_prev2);
            }
            r_tri.l0 = skin_point(k0, r_tri.l0);
            r_tri.l1 = skin_point(k1, r_tri.l1);
            r_tri.l2 = skin_point(k2, r_tri.l2);
            r_tri.n0 = skin_direction(k0, r_tri.n0);
            r_tri.n1 = skin_direction(k1, r_tri.n1);
            r_tri.n2 = skin_direction(k2, r_tri.n2);
        }
    }
}

#endif
