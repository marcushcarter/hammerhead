#version 460

#include "raster/raster_common.glsl"
#include "raster/raster_masked.glsl"
#include "simulation/particles/particle_draw.glsl"

layout(push_constant) uniform Push {
    CameraBuffer camera;
    GeometryBuffer geometry;
    ParticleFrameBuffer frame;
    uint sampler_index;
} pc;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in flat uint v_vis;
layout(location = 2) in flat uint v_material;
layout(location = 0) out uint o_vis;

void main() {
    if (raster_alpha_clipped(pc.geometry, v_material, v_uv, pc.sampler_index, pc.camera.alpha_dither, 0u)) discard;
    o_vis = v_vis;
}
