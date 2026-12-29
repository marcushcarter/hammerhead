#ifndef MESHLET_BOUNDS_GLSL
#define MESHLET_BOUNDS_GLSL

#include "geometry/geometry.glsl"

mat3 obb_quat_axes(vec4 p_q) {
    const vec4 q = normalize(p_q);
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    return mat3(
        vec3(1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y)),
        vec3(2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + w * x)),
        vec3(2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2.0 * (x * x + y * y)));
}

void meshlet_obb(GeometryBuffer p_geometry, Mesh p_mesh, uint p_meshlet, out vec3 r_center, out mat3 r_half_axes) {
    const uvec4 q = p_geometry.meshlet_bounds.data[p_meshlet];
    const vec3 c = vec3(q.x & 0xFFFFu, q.x >> 16u, q.y & 0xFFFFu) / 65535.0;
    const vec3 h = vec3(q.y >> 16u, q.z & 0xFFFFu, q.z >> 16u) / 65535.0 * length(p_mesh.pos_extent);
    const vec4 rot = vec4(float(int(q.w << 24u) >> 24), float(int(q.w << 16u) >> 24), float(int(q.w << 8u) >> 24), float(int(q.w) >> 24));
    const mat3 axes = obb_quat_axes(rot);
    r_center = p_mesh.pos_min + c * p_mesh.pos_extent;
    r_half_axes = mat3(axes[0] * h.x, axes[1] * h.y, axes[2] * h.z);
}

#endif
