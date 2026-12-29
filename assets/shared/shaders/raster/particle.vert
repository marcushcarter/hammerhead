#version 460

#include "raster/raster_common.glsl"
#include "simulation/particles/particle_draw.glsl"

layout(push_constant) uniform Push {
    CameraBuffer camera;
    GeometryBuffer geometry;
    ParticleFrameBuffer frame;
    uint sampler_index;
} pc;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out flat uint v_vis;
layout(location = 2) out flat uint v_material;

void main() {
    const uint index = uint(gl_InstanceIndex);
    const uint tri = uint(gl_VertexIndex) / 3u;
    const Particle p = pc.frame.particles.data[index];
    const ParticleType type = pc.frame.types.data[p.type];
    const ParticleVertex v = particle_vertex(type.segments, p.bend, pc.frame.cells.data[p.cell], tri, uint(gl_VertexIndex) % 3u);
    const vec3 world = p.position + particle_orient(pc.camera, type, p.position, p.rotation, v.position * p.size);
    gl_Position = pc.camera.curr_view_proj * vec4(world, 1.0);
    v_uv = v.uv;
    v_vis = vis_encode_particle(index, tri);
    v_material = type.material;
}
