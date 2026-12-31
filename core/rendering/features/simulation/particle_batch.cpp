#include <core/rendering/features/simulation/particle_batch.h>
#include <core/rendering/gpu/instance.h>
#include <core/assets/particle_asset.h>
#include <core/base/hash.h>
#include <algorithm>
#include <cmath>

namespace hh {

static float _random(uint32_t p_seed, uint32_t p_channel)
{
    const uint64_t h = hash_splitmix(((uint64_t)p_seed << 32) | p_channel);
    return (float)(h >> 40) * (1.0f / 16777216.0f);
}

ParticleBatch ParticleBatch::from(const ParticleAsset& p_asset)
{
    ParticleBatch batch;
    batch.material = p_asset.material;
    batch.segments = p_asset.shape == ParticleShape::BENT_QUAD ? std::clamp(p_asset.segments, 1u, ParticleAsset::MAX_SEGMENTS) : 1u;
    batch.flags = p_asset.facing == ParticleFacing::CAMERA ? PARTICLE_FACE_CAMERA : 0u;
    for (const ParticleCell& c : p_asset.cells) {
        const vec2 extent = c.max - c.min;
        const vec2 shape = vec2(extent.x * p_asset.atlas_aspect, extent.y);
        batch.cells.push_back({ vec4(c.min, extent), shape / std::max(std::max(shape.x, shape.y), 1e-6f) });
    }
    if (batch.cells.empty()) batch.cells.push_back({ vec4(0.0f, 0.0f, 1.0f, 1.0f), vec2(1.0f) });
    return batch;
}

ParticleSim ParticleSim::from(const ParticleAsset& p_asset)
{
    ParticleSim sim;
    sim.active = true;
    sim.script = p_asset.guid;
    sim.batch = ParticleBatch::from(p_asset);
    sim.params.tint_a = p_asset.tint_a;
    sim.params.tint_b = p_asset.tint_b;
    sim.params.size = p_asset.size;
    sim.params.bend = p_asset.shape == ParticleShape::BENT_QUAD ? radians(p_asset.bend) : vec2(0.0f);
    sim.params.capacity = CAPACITY;
    sim.params.cell_count = (uint32_t)sim.batch.cells.size();
    return sim;
}

void ParticleSim::step(float p_dt)
{
    params.dt = std::clamp(p_dt, 0.0f, MAX_DT);
    params.steps = params.dt > 0.0f ? std::max((uint32_t)std::ceil(params.dt * STEPS_PER_SECOND), 1u) : 0u;
}

void ParticleBatch::add(const ParticleAsset& p_asset, uint32_t p_seed, vec3 p_position, quat p_rotation, int32_t p_cell)
{
    const uint32_t count = std::max((uint32_t)cells.size(), 1u);
    GPUParticle p{};
    p.position = p_position;
    p.size = mix(p_asset.size.x, p_asset.size.y, _random(p_seed, 0));
    p.rotation = vec4(p_rotation.x, p_rotation.y, p_rotation.z, p_rotation.w);
    p.prev_position = p.position;
    p.prev_rotation = p.rotation;
    p.tint = instance_tint(vec4(mix(p_asset.tint_a, p_asset.tint_b, _random(p_seed, 1)), 1.0f));
    p.bend = p_asset.shape == ParticleShape::BENT_QUAD ? radians(mix(p_asset.bend.x, p_asset.bend.y, _random(p_seed, 2))) : 0.0f;
    p.cell = p_cell >= 0 && (uint32_t)p_cell < count ? (uint32_t)p_cell : std::min((uint32_t)(_random(p_seed, 3) * (float)count), count - 1);
    particles.push_back(p);
}

}
