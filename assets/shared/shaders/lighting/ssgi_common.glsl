#ifndef SSGI_COMMON_GLSL
#define SSGI_COMMON_GLSL

#include "common/gbuffer.glsl"
#include "lighting/ss_common.glsl"

const float SSGI_RADIUS = 0.13;
const float SSGI_THICKNESS = 0.035;
const float SSGI_FACING_MIN = 0.1;
const int SSGI_SLICES = 2;
const uint SSGI_SECTORS = 32u;
const float SSGI_DEPTH_MAX = 60000.0;
const float SSGI_AGE_MAX = 15.0;

struct SsgiView {
    vec3 center;
    vec3 dx;
    vec3 dy;
};

struct SsgiSlice {
    vec2 screen;
    vec3 view;
    vec3 tangent;
    float normal_angle;
    float normal_length;
};

ivec2 ssgi_full_pixel(ivec2 p_half, ivec2 p_full) { return min(p_half * 2, p_full - 1); }

vec3 ssgi_ray(mat4 p_inv_view_proj, vec3 p_camera, vec3 p_forward, vec2 p_ndc) {
    const vec4 h = p_inv_view_proj * vec4(p_ndc, 0.5, 1.0);
    const vec3 d = h.xyz / h.w - p_camera;
    return d / dot(d, p_forward);
}

SsgiView ssgi_view(mat4 p_inv_view_proj, vec3 p_camera) {
    const vec3 forward = ss_camera_forward(p_inv_view_proj, p_camera);
    SsgiView v;
    v.center = ssgi_ray(p_inv_view_proj, p_camera, forward, vec2(0.0));
    v.dx = ssgi_ray(p_inv_view_proj, p_camera, forward, vec2(1.0, 0.0)) - v.center;
    v.dy = ssgi_ray(p_inv_view_proj, p_camera, forward, vec2(0.0, 1.0)) - v.center;
    return v;
}

vec3 ssgi_position(SsgiView p_view, ivec2 p_pixel, float p_linear, ivec2 p_full) {
    const vec2 ndc = (vec2(p_pixel) + 0.5) * (2.0 / vec2(p_full)) - 1.0;
    return (p_view.center + p_view.dx * ndc.x + p_view.dy * ndc.y) * p_linear;
}

vec3 ssgi_normal(vec3 p_n, vec3 p_position) {
    const vec3 v = normalize(-p_position);
    return normalize(p_n + v * max(SSGI_FACING_MIN - dot(p_n, v), 0.0));
}

vec2 ssgi_noise(ivec2 p_half, uint p_frame) { return ss_random(p_half, p_frame, 0u); }

SsgiSlice ssgi_slice(SsgiView p_view, vec3 p_position, vec3 p_n, int p_index, float p_noise) {
    const float phi = (float(p_index) + p_noise) * SS_PI / float(SSGI_SLICES);
    SsgiSlice s;
    s.screen = vec2(cos(phi), sin(phi));
    s.view = normalize(-p_position);
    const vec3 along = normalize(p_view.dx) * s.screen.x + normalize(p_view.dy) * s.screen.y;
    s.tangent = normalize(along - s.view * dot(along, s.view));
    const vec2 n = vec2(dot(p_n, s.view), dot(p_n, s.tangent));
    s.normal_length = length(n);
    s.normal_angle = s.normal_length > 1e-4 ? clamp(atan(n.y, n.x), -0.5 * SS_PI, 0.5 * SS_PI) : 0.0;
    return s;
}

float ssgi_sector_angle(SsgiSlice p_slice, float p_sector) {
    return p_sector / float(SSGI_SECTORS) * SS_PI - 0.5 * SS_PI + p_slice.normal_angle;
}

vec3 ssgi_direction(SsgiSlice p_slice, float p_angle) {
    return p_slice.view * cos(p_angle) + p_slice.tangent * sin(p_angle);
}

uint ssgi_guide_pack(float p_depth, vec3 p_n, float p_age) {
    const uvec2 o = uvec2(round(clamp(gbuffer_encode_normal(p_n), 0.0, 1.0) * 63.0));
    return (packHalf2x16(vec2(min(p_depth, SSGI_DEPTH_MAX), 0.0)) & 0xFFFFu) | (o.x << 16u) | (o.y << 22u) | (uint(min(p_age, SSGI_AGE_MAX)) << 28u);
}

float ssgi_guide_depth(uint p_guide) { return unpackHalf2x16(p_guide).x; }
vec3 ssgi_guide_normal(uint p_guide) { return gbuffer_decode_normal(vec2((uvec2(p_guide) >> uvec2(16u, 22u)) & 0x3Fu) * (1.0 / 63.0)); }
float ssgi_guide_age(uint p_guide) { return float(p_guide >> 28u); }

#endif
