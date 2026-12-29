#ifndef PARTICLE_SIM_GLSL
#define PARTICLE_SIM_GLSL

#include "simulation/particles/particle_state.glsl"
#include "simulation/wind.glsl"
#include "terrain/terrain.glsl"
#include "sdf/sdf_common.glsl"

layout(push_constant) uniform Push {
    CameraBuffer camera;
    WindBuffer wind;
    ParticleSimBuffer sim;
    ParticleStateBuffer states;
    ParticleOutBuffer particles;
    ParticleArgsBuffer args;
    SdfClipmapBuffer sdf;
    TerrainBuffer terrain;
    vec2 screen_size;
    float px_per_unit;
    float min_radius_px;
    uint hiz_index;
    uint hiz_mips;
    uint hiz_enabled;
} pc;

float particle_size(uint p_seed) {
    return mix(pc.sim.size.x, pc.sim.size.y, particle_random(p_seed, RANDOM_SIZE));
}

#endif
