#pragma once
#include <core/assets/guid.h>
#include <core/rendering/gpu/particle.h>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <vector>

namespace hh {

struct ParticleAsset;

struct ParticleBatch
{
    Guid material;
    uint32_t segments = 1;
    uint32_t flags = 0;
    std::vector<GPUParticleCell> cells;
    std::vector<GPUParticle> particles;

    static constexpr int32_t RANDOM_CELL = -1;

    static ParticleBatch from(const ParticleAsset& p_asset);
    void add(const ParticleAsset& p_asset, uint32_t p_seed, vec3 p_position, quat p_rotation, int32_t p_cell = RANDOM_CELL);
};

struct ParticleSim
{
    static constexpr uint32_t CAPACITY = 16384;
    static constexpr float MAX_DT = 0.05f;
    static constexpr float STEPS_PER_SECOND = 120.0f;

    bool active = false;
    uint64_t id = 0;
    ParticleBatch batch;
    uint32_t spawn = 0;
    GPUParticleSim params{};

    static ParticleSim from(const ParticleAsset& p_asset);
    void step(float p_dt);
};

struct ParticleDraw
{
    uint32_t vertices = 0;
    uint32_t count = 0;
    uint32_t first = 0;
};

struct ParticleDraws
{
    std::vector<ParticleDraw> draws;
    bool simulated = false;
    uint32_t sim_count = 0;
    uint64_t sim_offset = 0;
};

}
