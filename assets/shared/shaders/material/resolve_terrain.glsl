#ifndef RESOLVE_TERRAIN_GLSL
#define RESOLVE_TERRAIN_GLSL

#include "material/resolve_surface.glsl"

const vec3 TERRAIN_ALBEDO = vec3(1.0);
const float TERRAIN_ROUGHNESS = 1.0;

bool resolve_terrain(uint p_vis, ivec2 p_coord, vec2 p_ndc, bool p_motion, out Surface r_s) {
    surface_defaults(r_s, TERRAIN_ROUGHNESS);
    r_s.albedo = (pc.flags & RESOLVE_PLAIN) != 0u ? vec3(1.0) : TERRAIN_ALBEDO;
    if (all(equal(uvec2(pc.terrain), uvec2(0u)))) return false;
    const float depth = texelFetch(u_textures[pc.depth_index], p_coord, 0).r;
    const vec3 world = pc.camera.position.xyz + camera_ray(pc.camera, p_ndc) * camera_linear_depth(pc.camera, depth);
    r_s.normal = terrain_normal(pc.terrain, world);
    if (p_motion) {
        const vec4 prev_clip = pc.camera.prev_view_proj * vec4(world, 1.0);
        if (prev_clip.w > 0.0) r_s.motion = ((p_ndc - pc.camera.jitter.xy) - (prev_clip.xy / prev_clip.w - pc.camera.jitter.zw)) * 0.5;
    }
    return true;
}

#endif
