#version 460

#include "shadows/sun_cascade_vertex.glsl"

void main() {
    vec2 uv;
    uint material;
    gl_Position = sun_cascade_vertex(false, uv, material);
}
