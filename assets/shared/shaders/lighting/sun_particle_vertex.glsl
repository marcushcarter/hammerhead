#ifndef SUN_PARTICLE_VERTEX_GLSL
#define SUN_PARTICLE_VERTEX_GLSL

#include "lighting/sun_particle_push.glsl"

vec4 sun_particle_vertex(SunParticle p_particle, out vec2 r_uv) {
    r_uv = vec2(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1) * pc.segment_step);
    const vec3 local = vec3(r_uv.x - 0.5, particle_arc(unpackHalf2x16(p_particle.bend_cell).x, r_uv.y - 0.5));
    const vec2 a = unpackHalf2x16(p_particle.axes[0]);
    const vec2 b = unpackHalf2x16(p_particle.axes[1]);
    const vec2 c = unpackHalf2x16(p_particle.axes[2]);
    const vec2 d = unpackHalf2x16(p_particle.axes[3]);
    const vec2 e = unpackHalf2x16(p_particle.axes[4]);
    vec3 clip = p_particle.center + vec3(a, b.x) * local.x + vec3(b.y, c) * local.y + vec3(d, e.x) * local.z;
    clip.z = max(clip.z, 0.0);
    return vec4(clip, 1.0);
}

#endif
