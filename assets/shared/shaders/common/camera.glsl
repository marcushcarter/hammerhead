#ifndef CAMERA_GLSL
#define CAMERA_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "geometry/instances.glsl"

layout(buffer_reference, scalar) readonly buffer CameraBuffer {
    mat4 prev_view_proj;
    mat4 curr_view_proj;
    vec4 position;
    vec4 frustum_planes[6];
    float near_z;
    float far_z;
    float tan_half_fov_y;
    float pre_exposure;
    mat4 inv_view_proj;
    vec4 jitter;
    SkinInstanceBuffer skins;
    JointBuffer joints;
    SkinCacheBuffer skin_cache;
    uint alpha_dither;
    uint _pad_dither;
    vec4 ray_base;
    vec4 ray_dx;
    vec4 ray_dy;
};

vec3 camera_ray(CameraBuffer p_camera, vec2 p_ndc) {
    return p_camera.ray_base.xyz + p_camera.ray_dx.xyz * p_ndc.x + p_camera.ray_dy.xyz * p_ndc.y;
}

float camera_linear_depth(CameraBuffer p_camera, float p_raw) {
    return p_camera.near_z * p_camera.far_z / (p_raw * (p_camera.far_z - p_camera.near_z) + p_camera.near_z);
}

bool frustum_cull_obb(CameraBuffer p_camera, mat4 p_model, vec3 p_center, mat3 p_half_axes) {
    const vec3 center = (p_model * vec4(p_center, 1.0)).xyz;
    const mat3 axes = mat3(p_model) * p_half_axes;
    for (int i = 0; i < 6; i++) {
        const vec4 pl = p_camera.frustum_planes[i];
        const vec3 reach = abs(pl.xyz * axes);
        if (dot(pl.xyz, center) + pl.w < -(reach.x + reach.y + reach.z)) return true;
    }
    return false;
}

bool frustum_cull_box(CameraBuffer p_camera, mat4 p_model, vec3 p_min, vec3 p_extent) {
    const vec3 half_extent = p_extent * 0.5;
    return frustum_cull_obb(p_camera, p_model, p_min + half_extent, mat3(half_extent.x, 0.0, 0.0, 0.0, half_extent.y, 0.0, 0.0, 0.0, half_extent.z));
}

bool frustum_cull_sphere(CameraBuffer p_camera, vec3 p_center, float p_radius) {
    for (int i = 0; i < 6; i++) {
        vec4 pl = p_camera.frustum_planes[i];
        if (dot(pl.xyz, p_center) + pl.w < -p_radius) return true;
    }
    return false;
}

#endif
