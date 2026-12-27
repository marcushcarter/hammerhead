#ifndef PARTICLE_LOOK_GLSL
#define PARTICLE_LOOK_GLSL

#include "simulation/particles/particle_state.glsl"

const float PARTICLE_GROW_TIME = 0.2;
const float PARTICLE_SHRINK_TIME = 0.5;
const float PARTICLE_BOUNDS_SCALE = 0.75;

float particle_look_size(ParticleSimBuffer p_sim, uint p_seed, float p_age) {
    return mix(p_sim.size.x, p_sim.size.y, particle_random(p_seed, RANDOM_SIZE)) * clamp(p_age / PARTICLE_GROW_TIME, 0.0, 1.0) * clamp((p_sim.lifetime - p_age) / PARTICLE_SHRINK_TIME, 0.0, 1.0);
}

bool particle_too_small(CameraBuffer p_camera, vec3 p_center, float p_radius, float p_px_per_unit, float p_min_radius_px) {
    const float d = distance(p_center, p_camera.position.xyz);
    return d > p_radius && p_radius * p_px_per_unit < p_min_radius_px * d;
}

float particle_look_bend(ParticleSimBuffer p_sim, uint p_seed) {
    return mix(p_sim.bend.x, p_sim.bend.y, particle_random(p_seed, RANDOM_BEND));
}

uint particle_look_cell(ParticleSimBuffer p_sim, uint p_seed) {
    const uint cells = max(p_sim.cell_count, 1u);
    return min(uint(particle_random(p_seed, RANDOM_CELL) * float(cells)), cells - 1u);
}

#endif
