#version 460

layout(location = 0) in vec2 v_local;
layout(location = 1) flat in vec2 v_rotation;
layout(location = 0) out vec4 o_color;

void main() {
    const float k = max(1.0 - dot(v_local, v_local), 0.0);
    const float w = k * k;
    const vec2 n = vec2(v_rotation.x * v_local.x - v_rotation.y * v_local.y, v_rotation.y * v_local.x + v_rotation.x * v_local.y);
    o_color = vec4(n * w, w, 0.0);
}
