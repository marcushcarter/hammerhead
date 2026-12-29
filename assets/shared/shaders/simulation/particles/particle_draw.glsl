#ifndef PARTICLE_DRAW_GLSL
#define PARTICLE_DRAW_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "common/camera.glsl"

const uint PARTICLE_FACE_CAMERA = 1u << 0u;
const uint PARTICLE_SHOW_STATE = 1u << 1u;
const float PARTICLE_BEND_MIN = 1e-3;

struct Particle {
    vec3 position;
    float size;
    vec4 rotation;
    vec3 prev_position;
    uint type;
    vec4 prev_rotation;
    uint tint;
    float bend;
    uint cell;
};

struct ParticleCell {
    vec4 rect;
    vec2 scale;
};

struct ParticleType {
    uint material;
    uint segments;
    uint flags;
    uint _pad;
};

layout(buffer_reference, scalar) readonly buffer ParticleTypeBuffer { ParticleType data[]; };
layout(buffer_reference, scalar) readonly buffer ParticleBuffer { Particle data[]; };
layout(buffer_reference, scalar) readonly buffer ParticleCellBuffer { ParticleCell data[]; };
layout(buffer_reference, scalar) readonly buffer ParticleFrameBuffer {
    ParticleTypeBuffer types;
    ParticleBuffer particles;
    ParticleCellBuffer cells;
};

struct ParticleVertex {
    vec3 position;
    vec3 normal;
    vec2 uv;
};

vec3 particle_rotate(vec4 p_q, vec3 p_v) {
    return p_v + 2.0 * cross(p_q.xyz, cross(p_q.xyz, p_v) + p_q.w * p_v);
}

vec3 particle_orient(CameraBuffer p_camera, ParticleType p_type, vec3 p_position, vec4 p_rotation, vec3 p_v) {
    if ((p_type.flags & PARTICLE_FACE_CAMERA) == 0u) return particle_rotate(p_rotation, p_v);
    const vec3 to_camera = p_camera.position.xyz - p_position;
    const vec3 n = dot(to_camera, to_camera) > 1e-12 ? normalize(to_camera) : vec3(0.0, 0.0, 1.0);
    const vec3 right = normalize(cross(p_camera.ray_dy.xyz, n));
    const vec3 up = cross(n, right);
    return right * p_v.x + n * p_v.y - up * p_v.z;
}

vec2 particle_arc(float p_bend, float p_s) {
    if (abs(p_bend) < PARTICLE_BEND_MIN) return vec2(0.0, p_s);
    const float angle = p_bend * p_s;
    return vec2(1.0 - cos(angle), sin(angle)) / p_bend;
}

ParticleVertex particle_vertex(uint p_segments, float p_bend, ParticleCell p_cell, uint p_tri, uint p_corner) {
    const vec2 even[3] = vec2[3](vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(0.0, 1.0));
    const vec2 odd[3] = vec2[3](vec2(1.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0));
    const vec2 corner = (p_tri & 1u) == 0u ? even[p_corner] : odd[p_corner];
    ParticleVertex v;
    const vec2 uv = vec2(corner.x, (float(p_tri >> 1u) + corner.y) / float(p_segments));
    v.uv = p_cell.rect.xy + p_cell.rect.zw * uv;
    const float s = uv.y - 0.5;
    const float angle = p_bend * s;
    v.position = vec3(uv.x - 0.5, particle_arc(p_bend, s)) * p_cell.scale.xyy;
    v.normal = vec3(0.0, cos(angle), -sin(angle));
    return v;
}

#endif
