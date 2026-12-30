#version 460

layout(location = 0) in vec2 v_local;
layout(location = 0) out vec4 o_color;

void main() {
    const float k = max(1.0 - dot(v_local, v_local), 0.0);
    o_color = vec4(k * k);
}
