#ifndef TONEMAP_GLSL
#define TONEMAP_GLSL

#include "common/color.glsl"

vec3 aces_hill(vec3 p_c) {
    const mat3 aces_in = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 aces_out = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    vec3 c = aces_in * p_c;
    c = (c * (c + 0.0245786) - 0.000090537) / (c * (0.983729 * c + 0.4329510) + 0.238081);
    return clamp(aces_out * c, 0.0, 1.0);
}

vec3 agx_punchy(vec3 p_c) {
    const mat3 inset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051, 0.0784335999999992, 0.878468636469772, 0.0784336, 0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const mat3 outset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438, -0.0980208811401368, 1.15190312990417, -0.0980434501171241, -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    const vec3 x = clamp((log2(max(inset * p_c, vec3(1e-10))) + 12.47393) / 16.5, 0.0, 1.0);
    const vec3 x2 = x * x;
    const vec3 x4 = x2 * x2;
    vec3 v = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
    v = pow(max(v, vec3(0.0)), vec3(1.22));
    const float luminance = dot(v, vec3(0.2126, 0.7152, 0.0722));
    return outset * (luminance + 1.28 * (v - luminance));
}

vec4 display_output(vec3 p_hdr, ivec2 p_pixel, bool p_studio) {
    vec3 display = p_studio ? agx_punchy(p_hdr) : linear_to_srgb(aces_hill(p_hdr));
    const vec2 f = vec2(p_pixel) + 0.5;
    const float n0 = fract(52.9829189 * fract(dot(f, vec2(0.06711056, 0.00583715))));
    const float n1 = fract(52.9829189 * fract(dot(f + 17.0, vec2(0.06711056, 0.00583715))));
    display += (n0 + n1 - 1.0) / 255.0;
    return vec4(srgb_to_linear(clamp(display, 0.0, 1.0)), 1.0);
}

vec4 display_output(vec3 p_hdr, ivec2 p_pixel) {
    return display_output(p_hdr, p_pixel, false);
}

vec3 hdr_display(vec3 p_hdr, float p_peak) {
    const vec3 x = max(p_hdr, vec3(0.0));
    const float knee = min(1.0, 0.5 * p_peak);
    const float range = max(p_peak - knee, 1e-4);
    const vec3 t = max(x - knee, vec3(0.0)) / range;
    return mix(x, knee + range * t / (1.0 + t), greaterThan(x, vec3(knee)));
}

#endif
