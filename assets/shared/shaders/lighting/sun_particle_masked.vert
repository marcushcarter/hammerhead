#version 460

#include "lighting/sun_particle_vertex.glsl"

layout(location = 0) out vec2 v_uv;

void main() {
    const SunParticle particle = pc.list.data[gl_InstanceIndex];
    vec2 uv;
    gl_Position = sun_particle_vertex(particle, uv);
    const vec4 rect = pc.cells.data[particle.bend_cell >> 16u].rect;
    v_uv = rect.xy + rect.zw * uv;
}
