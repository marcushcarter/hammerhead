#ifndef PARTICLE_COLLISION_GLSL
#define PARTICLE_COLLISION_GLSL

#include "common/color.glsl"
#include "common/geometry.glsl"

layout(set = 0, binding = 0) uniform texture3D u_textures3d[];
layout(set = 0, binding = 0) uniform utexture3D u_utextures3d[];
layout(set = 0, binding = 2) uniform sampler u_samplers[];

#include "lighting/sdf_trace.glsl"

const uint COLLISION_LEVEL = 0u;
const float COLLISION_NORMAL_RANGE = 0.75;
const float COLLISION_CURVE_LIFT = 0.25;

struct ParticleSurface {
    vec3 normal;
    float distance;
    bool mesh;
    bool mesh_known;
};

bool sdf_terrain_at(SdfLevel p_level, vec3 p_position) {
    const int n = int(pc.sdf.resolution);
    const ivec3 v = ivec3(floor(p_position / p_level.voxel));
    return texelFetch(u_utextures3d[nonuniformEXT(p_level.material_index)], ((v % n) + n) % n, 0).r == SDF_MATERIAL_TERRAIN;
}

vec3 sdf_mesh_normal(SdfLevel p_level, vec3 p_position, float p_distance, out float r_lift) {
    const vec2 k = vec2(1.0, -1.0) * p_level.voxel;
    const vec4 d = vec4(
        sdf_sample(pc.sdf, p_level, p_position + k.xyy),
        sdf_sample(pc.sdf, p_level, p_position + k.yyx),
        sdf_sample(pc.sdf, p_level, p_position + k.yxy),
        sdf_sample(pc.sdf, p_level, p_position + k.xxx));
    r_lift = max(0.0, dot(d, vec4(0.25)) - p_distance) * COLLISION_CURVE_LIFT;
    const vec3 g = vec3(d.x - d.y - d.z + d.w, -d.x - d.y + d.z + d.w, -d.x + d.y - d.z + d.w);
    const float len = length(g);
    return len > 1e-6 ? g / len : vec3(0.0, 1.0, 0.0);
}

ParticleSurface particle_surface(vec3 p_position) {
    ParticleSurface s;
    s.normal = vec3(0.0, 1.0, 0.0);
    s.distance = p_position.y - pc.sim.ground;
    s.mesh = false;
    s.mesh_known = false;

    if (any(notEqual(uvec2(pc.terrain), uvec2(0u))) && pc.terrain.height_scale > 0.0) {
        const vec4 origin = pc.terrain.origin_spacing;
        const vec2 at = (p_position.xz - origin.xz) / origin.w;
        if (all(greaterThanEqual(at, vec2(0.0))) && all(lessThanEqual(at, vec2(pc.terrain.samples_x - 1u, pc.terrain.samples_y - 1u)))) {
            float step;
            const float height = origin.y + terrain_height(pc.terrain, at, step);
            const vec3 n = terrain_normal(pc.terrain, vec3(p_position.x, height, p_position.z));
            const float d = (p_position.y - height) * n.y;
            if (d < s.distance) {
                s.distance = d;
                s.normal = n;
            }
        }
    }

    if (!sdf_on(pc.sdf) || (pc.sdf.valid_mask & (1u << COLLISION_LEVEL)) == 0u) return s;
    const SdfLevel level = pc.sdf.levels[COLLISION_LEVEL];
    if (!sdf_inside(level, p_position)) return s;
    s.mesh_known = true;
    const float d = sdf_sample(pc.sdf, level, p_position);
    if (d >= s.distance || sdf_terrain_at(level, p_position)) return s;
    s.distance = d;
    s.mesh = true;
    if (d < COLLISION_NORMAL_RANGE) {
        float lift;
        s.normal = sdf_mesh_normal(level, p_position, d, lift);
        s.distance = d - lift;
    }
    return s;
}

#endif
