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
    if (pc.encode != 1) c = srgb_to_linear(c);
    if (pc.encode == 2) c = hdr10_encode(c);
    o_color = vec4(c, 1.0);
}
