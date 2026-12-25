#ifndef SS_COMMON_GLSL
#define SS_COMMON_GLSL

const uint SS_NONE = 0xFFFFFFFFu;
const float SS_DEPTH_SKY = 0.0;
const vec3 SS_LUMA = vec3(0.2126, 0.7152, 0.0722);
const float SS_PI = 3.14159265359;
const float SS_EDGE_PIXELS = 2.0;

float ss_linear_depth(float p_raw, float p_near, float p_far) {
    return p_raw == 0.0 ? SS_DEPTH_SKY : p_near * p_far / (p_raw * (p_far - p_near) + p_near);
}

bool ss_finite(vec4 p_v) {
    return !any(isnan(p_v)) && !any(isinf(p_v));
}

bool ss_inside(vec2 p_uv, ivec2 p_full) {
    const vec2 px = p_uv * vec2(p_full);
    return all(greaterThanEqual(px, vec2(SS_EDGE_PIXELS))) && all(lessThan(px, vec2(p_full) - SS_EDGE_PIXELS));
}

vec3 ss_clamp_luminance(vec3 p_radiance, float p_max) {
    if (any(isnan(p_radiance)) || any(isinf(p_radiance))) return vec3(0.0);
    const vec3 r = max(p_radiance, vec3(0.0));
    const float l = dot(r, SS_LUMA);
    return l > p_max ? r * (p_max / l) : r;
}

float ss_ign(vec2 p_pixel) {
    return fract(52.9829189 * fract(dot(p_pixel, vec2(0.06711056, 0.00583715))));
}

vec2 ss_random(ivec2 p_pixel, uint p_frame, uint p_salt) {
    const float f = float(p_frame & 63u);
    const vec2 salt = vec2(float(p_salt) * 17.0, float(p_salt) * 31.0);
    const float a = ss_ign(vec2(p_pixel) + salt + 5.588238 * f);
    const float b = ss_ign(vec2(p_pixel.yx) + salt.yx + 5.588238 * f + vec2(13.0, 7.0));
    return fract(vec2(a, b) + vec2(0.7548776662, 0.5698402910) * f);
}

#endif
