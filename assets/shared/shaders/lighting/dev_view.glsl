#ifndef DEV_VIEW_GLSL
#define DEV_VIEW_GLSL

#include "common/constants.glsl"
#include "lighting/dev_light.glsl"
#include "lighting/studio_shadow.glsl"

vec3 dev_world(ivec2 p_pixel, float p_depth) {
    const vec2 ndc = (vec2(p_pixel) + 0.5) * (2.0 / vec2(pc.width, pc.height)) - 1.0;
    return pc.camera.position.xyz + camera_ray(pc.camera, ndc) * camera_linear_depth(pc.camera, p_depth);
}

float dev_depth(ivec2 p_pixel) {
    return texelFetch(u_textures[pc.depth_index], clamp(p_pixel, ivec2(0), ivec2(pc.width, pc.height) - 1), 0).r;
}

void dev_main() {
    const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (p.x >= int(pc.width) || p.y >= int(pc.height)) return;
    const float depth = dev_depth(p);
    if (depth == 0.0) {
        imageStore(u_storage_rgba16f[pc.out_slot], p, vec4(DEV_SKY * pc.camera.pre_exposure, 1.0));
        return;
    }
    const vec3 world = dev_world(p, depth);
    const ivec2 dx = ivec2(1, 0);
    const ivec2 dy = ivec2(0, 1);
    const float left = dev_depth(p - dx);
    const float right = dev_depth(p + dx);
    const float down = dev_depth(p - dy);
    const float up = dev_depth(p + dy);
    const vec3 ex = abs(right - depth) < abs(left - depth) ? dev_world(p + dx, right) - world : world - dev_world(p - dx, left);
    const vec3 ey = abs(up - depth) < abs(down - depth) ? dev_world(p + dy, up) - world : world - dev_world(p - dy, down);
    const vec3 c = cross(ex, ey);
    vec3 n = dot(c, c) > 1e-20 ? normalize(c) : vec3(0.0, 1.0, 0.0);
    if (dot(n, pc.camera.position.xyz - world) < 0.0) n = -n;
    const float n_dot_l = clamp(dot(n, -pc.direct_light.direction), 0.0, 1.0);
    float sun = 0.0;
    if (n_dot_l > 0.0) {
        sun = sun_shadow_maps(world, n);
        sun *= n_dot_l;
    }
    const vec3 ambient = mix(DEV_GROUND, DEV_SKY, n.y * 0.5 + 0.5);
    imageStore(u_storage_rgba16f[pc.out_slot], p, vec4(min((pc.direct_light.illuminance * (sun / PI) + ambient) * pc.camera.pre_exposure, vec3(HDR_MAX)), 1.0));
}

#endif
