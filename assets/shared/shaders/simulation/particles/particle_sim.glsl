#ifndef PARTICLE_SIM_GLSL
#define PARTICLE_SIM_GLSL

#include "common/particles.glsl"
#include "common/wind.glsl"
#include "common/terrain.glsl"
#include "lighting/sdf_common.glsl"

const uint PARTICLE_DEAD = 0u;
const uint PARTICLE_FALLING = 1u;
const uint PARTICLE_RESTING = 2u;

const uint RANDOM_SIZE = 0u;
const uint RANDOM_TINT = 1u;
const uint RANDOM_BEND = 2u;
const uint RANDOM_CELL = 3u;
const uint RANDOM_LIFT = 4u;
const uint RANDOM_DRAG = 5u;
const uint RANDOM_BIAS = 6u;
const uint RANDOM_LAYER = 7u;
const uint RANDOM_TILT = 8u;
const uint RANDOM_POSITION = 10u;
const uint RANDOM_ROTATION = 13u;
const uint RANDOM_SPIN = 17u;

struct ParticleState {
    vec3 position;
    float age;
    vec3 velocity;
    float rest;
    vec4 rotation;
    vec3 spin;
    uint seed;
    vec3 prev_position;
    uint status;
    vec4 prev_rotation;
};

layout(buffer_reference, scalar) buffer ParticleStateBuffer { ParticleState data[]; };
layout(buffer_reference, scalar) writeonly buffer ParticleOutBuffer { Particle data[]; };
layout(buffer_reference, scalar) buffer ParticleArgsBuffer {
    uint vertex_count;
    uint instance_count;
    uint first_vertex;
    uint first_instance;
};
layout(buffer_reference, scalar) readonly buffer ParticleSimBuffer {
    vec3 spawn_center;
    float spawn_radius;
    vec3 tint_a;
    float gravity;
    vec3 tint_b;
    float ground;
    vec2 size;
    vec2 bend;
    vec2 drift;
    float time;
    float dt;
    float lifetime;
    uint steps;
    uint capacity;
    uint first;
    uint count;
    uint cell_count;
    uint show_state;
};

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

uint particle_hash(uint p_x) {
    const uint s = p_x * 747796405u + 2891336453u;
    const uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

float particle_random(uint p_seed, uint p_channel) {
    return float(particle_hash(particle_hash(p_seed) + p_channel) >> 8u) / 16777216.0;
}

vec3 particle_random3(uint p_seed, uint p_channel) {
    return vec3(particle_random(p_seed, p_channel), particle_random(p_seed, p_channel + 1u), particle_random(p_seed, p_channel + 2u));
}

float particle_size(uint p_seed) {
    return mix(pc.sim.size.x, pc.sim.size.y, particle_random(p_seed, RANDOM_SIZE));
}

#endif
