#version 460

#include "lighting/sun_particle_vertex.glsl"

void main() {
    vec2 uv;
    gl_Position = sun_particle_vertex(pc.list.data[gl_InstanceIndex], uv);
}
