#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "splash/splash_common.glsl"
#include "common/color.glsl"

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

float hash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
vec3 draw_buttons(vec3 c) {
    const vec2 p = gl_FragCoord.xy;
    const float left = pc.width - pc.button.x * 2.0;
    if (pc.button.x <= 0.0 || p.y >= pc.button.y || p.x < left) return c;
    const uint index = p.x >= pc.width - pc.button.x ? 2u : 1u;
    const bool hovered = pc.hover == index;
    if (hovered) c = index == 2u ? vec3(196.0, 43.0, 28.0) / 255.0 : vec3(32.0, 33.0, 35.0) / 255.0;
    const vec2 center = floor(vec2(left + pc.button.x * (float(index) - 0.5), pc.button.y * 0.5));
    const vec2 d = p - center;
    float ink;
    if (index == 1u) {
        ink = step(abs(d.x), pc.glyph) * step(abs(d.y - 0.5), 0.25);
    } else {
        const float line = min(abs(d.x - d.y), abs(d.x + d.y)) * 0.7071;
        ink = clamp(1.1 - line, 0.0, 1.0) * step(max(abs(d.x), abs(d.y)), pc.glyph);
    }
    return mix(c, vec3(hovered ? 1.0 : 0.45), ink);
}

void main() {
    const vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);
    vec2 k = (uv - 0.5) * pc.fringe;
    vec3 c = vec3(splash_sample(pc.images[0], uv + k).r, splash_sample(pc.images[0], uv).g, splash_sample(pc.images[0], uv - k).b);
    c = mix(c, splash_sample(pc.images[2], uv).rgb, pc.blur);
    c += splash_sample(pc.images[1], uv).rgb * pc.bloom;
    c *= pc.fade;

    vec3 over = max(c - 0.8, 0.0);
    c = min(c, 0.8) + 0.2 * over / (over + 0.2);
    c = pow(max(c, vec3(1e-8)), vec3(1.0 / 2.2));

    float n = hash(gl_FragCoord.xy) + hash(gl_FragCoord.xy + 57.0) - 1.0;
    c = clamp(c + n / 255.0 * step(1e-5, pc.fade), 0.0, 1.0);
    c = draw_buttons(c);
    if (pc.encode != 1) c = srgb_to_linear(c);
    if (pc.encode == 2) c = hdr10_encode(c);
    o_color = vec4(c, 1.0);
}
