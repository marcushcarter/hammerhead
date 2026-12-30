#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "splash/splash_common.glsl"

layout(location = 0) out vec2 v_local;

void main() {
    const SplashSpark s = pc.sparks.sparks[gl_InstanceIndex];
    v_local = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 2.0 - 1.0;
    const vec2 rotation = vec2(cos(s.angle), sin(s.angle));
    const vec2 o = v_local * s.radius;
    const vec2 turned = vec2(rotation.x * o.x - rotation.y * o.y, rotation.y * o.x + rotation.x * o.y);
    gl_Position = vec4((s.center + turned) / pc.half_view, 0.0, 1.0);
}
