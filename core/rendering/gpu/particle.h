#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

static constexpr uint32_t MAX_PARTICLES = 1u << 20;
static constexpr uint32_t PARTICLE_FACE_CAMERA = 1u << 0;
static constexpr uint32_t PARTICLE_SHOW_STATE = 1u << 1;
static constexpr uint32_t PARTICLE_STATE_SIZE = 96;

struct GPUParticle
{
    vec3 position;
    float size;
    vec4 rotation;
    vec3 prev_position;
    uint32_t type;
    vec4 prev_rotation;
    uint32_t tint;
    float bend;
    uint32_t cell;
};
static_assert(sizeof(GPUParticle) == 76, "GPUParticle layout changed");

struct GPUParticleType
{
    uint32_t material;
    uint32_t segments;
    uint32_t flags;
    uint32_t _pad;
};
static_assert(sizeof(GPUParticleType) == 16, "GPUParticleType layout changed");

struct GPUParticleCell
{
    vec4 rect;
    vec2 scale;
};
static_assert(sizeof(GPUParticleCell) == 24, "GPUParticleCell layout changed");

struct GPUParticleSim
{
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
    uint32_t steps;
    uint32_t capacity;
    uint32_t first;
    uint32_t count;
    uint32_t cell_count;
    uint32_t show_state;
};
static_assert(sizeof(GPUParticleSim) == 108, "GPUParticleSim must match simulation/particles/particle_sim.glsl");

struct GPUParticleFrame
{
    uint64_t types;
    uint64_t particles;
    uint64_t cells;
};
static_assert(sizeof(GPUParticleFrame) == 24, "GPUParticleFrame layout changed");

}
