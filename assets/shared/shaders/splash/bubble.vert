#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "splash/splash_common.glsl"

layout(location = 0) out vec2 v_local;
layout(location = 1) flat out vec2 v_rotation;

void main() {
    const SplashBubble b = pc.bubbles.bubbles[gl_InstanceIndex];
    v_local = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 2.0 - 1.0;
    v_rotation = vec2(cos(b.angle), sin(b.angle));
    const vec2 o = v_local * b.radius;
    const vec2 turned = vec2(v_rotation.x * o.x - v_rotation.y * o.y, v_rotation.y * o.x + v_rotation.x * o.y);
    gl_Position = vec4((b.center + turned) / pc.half_view, 0.0, 1.0);
}
