#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require

#include "editor/wind_overlay_common.glsl"

layout(set = 0, binding = 0) uniform texture2D u_textures[];

layout(location = 0) in vec4 v_color;
layout(location = 1) in float v_side;

layout(location = 0) out vec4 o_color;

const float HIDDEN_ALPHA = 0.15;
const float DEPTH_TOLERANCE = 1e-3;
const float MIN_ALPHA = 1.0 / 255.0;

void main() {
    float alpha = clamp(ARROW_HALF_WIDTH_PX + 0.5 - abs(v_side), 0.0, 1.0) * v_color.a;
    const ivec2 sp = clamp(ivec2(gl_FragCoord.xy * vec2(pc.depth_size) / vec2(pc.out_size)), ivec2(0), ivec2(pc.depth_size) - 1);
    const float scene = texelFetch(u_textures[pc.depth_index], sp, 0).r * (1.0 - DEPTH_TOLERANCE);
    if (gl_FragCoord.z < scene) alpha *= HIDDEN_ALPHA;
    if (alpha < MIN_ALPHA) discard;
    o_color = vec4(v_color.rgb, alpha);
}
