#include <core/rendering/features/simulation/particle_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/resources/render_resources.h>
#include <core/rendering/features/geometry/sdf_feature.h>
#include <core/rendering/resources/material_cache.h>
#include <algorithm>
#include <cstddef>
#include <cstring>

namespace hh {

static constexpr VkDeviceSize SECTION_ALIGN = 16;

static VkDeviceSize _align(VkDeviceSize p_size)
{
    return (p_size + SECTION_ALIGN - 1) & ~(SECTION_ALIGN - 1);
}

bool ParticleFeature::_upload(uint32_t p_slot)
{
    ParticleDraws& frame_draws = ctx->view->frame.particle_draws;
    frame_draws = {};
    std::vector<ParticleDraw>& draws = frame_draws.draws;
    if (p_slot >= buffers.size()) return false;
    const ParticleSim& sim = ctx->view->particle_sim;
    const bool simulate = sim.active && _create_states();

    std::vector<GPUParticleType> types;
    std::vector<GPUParticleCell> cells;
    std::vector<uint32_t> cell_base;
    uint32_t total = 0;
    const auto add_type = [&](const ParticleBatch& p_batch) {
        const uint32_t segments = std::max(p_batch.segments, 1u);
        types.push_back({ ctx->resources->materials.index_of(p_batch.material), segments, p_batch.flags, 0u });
        cell_base.push_back((uint32_t)cells.size());
        cells.insert(cells.end(), p_batch.cells.begin(), p_batch.cells.end());
        return segments * 6u;
    };
    if (simulate) sim_vertices = add_type(sim.batch);
    for (const ParticleBatch& batch : ctx->view->particles) {
        if (simulate) break;
        const uint32_t count = std::min<uint32_t>((uint32_t)batch.particles.size(), MAX_PARTICLES - total);
        if (count == 0) continue;
        draws.push_back({ add_type(batch), count, total });
        total += count;
    }
    if (total == 0 && !simulate) return false;

    const VkDeviceSize types_offset = _align(sizeof(GPUParticleFrame));
    const VkDeviceSize cells_offset = _align(types_offset + types.size() * sizeof(GPUParticleType));
    const VkDeviceSize params_offset = _align(cells_offset + cells.size() * sizeof(GPUParticleCell));
    const VkDeviceSize particles_offset = _align(params_offset + sizeof(GPUParticleSim));
    const VkDeviceSize size = particles_offset + (VkDeviceSize)total * sizeof(GPUParticle);

    drivers::DeviceDriverVulkan::Buffer& buffer = buffers[p_slot];
    if (!buffer.buffer || capacities[p_slot] < size) {
        VkDeviceSize capacity = std::max(capacities[p_slot], MIN_BUFFER_SIZE);
        while (capacity < size) capacity *= 2;
        if (buffer.buffer) ctx->dd->buffer_free(buffer);
        buffer = ctx->dd->buffer_create({ .size = capacity, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .device_local = false, .host_visible = true, .pool = ctx->dd->bar_pool(), .name = "particles" });
        capacities[p_slot] = buffer.buffer ? capacity : 0;
        if (!buffer.buffer) {
            draws.clear();
            return false;
        }
    }

    bytes.resize(size);
    const GPUParticleFrame header{ buffer.device_address + types_offset, simulate ? 0 : buffer.device_address + particles_offset, buffer.device_address + cells_offset };
    std::memcpy(bytes.data(), &header, sizeof(header));
    std::memcpy(bytes.data() + types_offset, types.data(), types.size() * sizeof(GPUParticleType));
    std::memcpy(bytes.data() + cells_offset, cells.data(), cells.size() * sizeof(GPUParticleCell));
    if (simulate) {
        if (sim.id != sim_id) {
            sim_id = sim.id;
            sim_spawned = 0;
        }
        GPUParticleSim params = sim.params;
        sim_spawn = std::min(sim.spawn, params.capacity);
        params.first = sim_spawned;
        params.count = sim_spawn;
        std::memcpy(bytes.data() + params_offset, &params, sizeof(params));
        sim_spawned += sim_spawn;
        frame_draws.simulated = true;
        frame_draws.sim_count = std::min(sim_spawned, ParticleSim::CAPACITY);
        frame_draws.sim_offset = params_offset;
        frame_draws.cells_offset = cells_offset;
        frame_draws.sim_material = types[0].material;
        frame_draws.sim_segments = types[0].segments;
        frame_draws.sim_flags = types[0].flags;
    }
    uint8_t* out = bytes.data() + particles_offset;
    uint32_t type = 0;
    for (const ParticleBatch& batch : ctx->view->particles) {
        if (type >= draws.size()) break;
        if (batch.particles.empty()) continue;
        for (uint32_t i = 0; i < draws[type].count; ++i) {
            GPUParticle p = batch.particles[i];
            p.type = type;
            p.cell += cell_base[type];
            std::memcpy(out, &p, sizeof(p));
            out += sizeof(p);
        }
        type++;
    }
    ctx->dd->buffer_update(buffer, bytes.data(), size);
    ctx->dd->buffer_flush(buffer, 0, size);
    return true;
}

bool ParticleFeature::_create_states()
{
    if (!states.buffer) {
        states = ctx->dd->buffer_create({ .size = (VkDeviceSize)ParticleSim::CAPACITY * PARTICLE_STATE_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .device_local = true, .host_visible = false, .name = "particle_states" });
        sim_id = 0;
        sim_spawned = 0;
    }
    return states.buffer != VK_NULL_HANDLE;
}

void ParticleFeature::_dispatch(RenderGraph::CommandList& cl, const drivers::DeviceDriverVulkan::Pipeline& p_pipe, const char* p_name, uint32_t p_count)
{
    SimPush pc{};
    pc.camera_addr = cl.graph->buffer("Camera")->device_address;
    pc.wind_addr = cl.graph->buffer("Wind")->device_address;
    pc.sim_addr = cl.graph->buffer("Particles")->device_address + ctx->view->frame.particle_draws.sim_offset;
    pc.states_addr = states.device_address;
    pc.sdf_addr = SdfFeature::address(cl);
    auto* terrain = cl.graph->buffer("TerrainHeights") ? cl.graph->buffer("Terrain") : nullptr;
    pc.terrain_addr = terrain ? terrain->device_address : 0;
    cl.dd->command_bind_pipeline(cl.cmd, p_pipe);
    cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
    cl.dispatch(p_name, (p_count + GROUP_SIZE - 1) / GROUP_SIZE);
}

void ParticleFeature::_create_sim_passes()
{
    constexpr VkPipelineStageFlags2 COMPUTE = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkAccessFlags2 READ = VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    constexpr VkAccessFlags2 WRITE = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;

    static constexpr auto read_world = [](RenderGraph::Builder& b) {
        b.read_buffer("Particles", COMPUTE, READ);
        b.read_buffer("Wind", COMPUTE, READ);
        SdfFeature::read(b);
        if (b.graph->buffer_resource("TerrainHeights")) {
            b.read_buffer("Terrain", COMPUTE, VK_ACCESS_2_UNIFORM_READ_BIT);
            b.read_buffer("TerrainHeights", COMPUTE, READ);
        }
    };

    reset_pass.name = "ParticleReset";
    reset_pass.category = PASS_CATEGORY_EFFECTS;
    reset_pass.setup = [](RenderGraph::Builder& b) {
        b.create_buffer("ParticleDrawn", { .size = (VkDeviceSize)ParticleSim::CAPACITY * sizeof(GPUParticle), .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .device_local = true });
        b.create_buffer("ParticleArgs", { .size = sizeof(VkDrawIndirectCommand), .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .device_local = true });
        b.write_buffer("ParticleArgs", VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    };
    reset_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* drawn = cl.graph->buffer("ParticleDrawn");
        if (!drawn) return;
        drivers::DeviceDriverVulkan::Buffer& frame = *cl.graph->buffer("Particles");
        cl.dd->buffer_update(frame, &drawn->device_address, sizeof(drawn->device_address), offsetof(GPUParticleFrame, particles));
        cl.dd->buffer_flush(frame, 0, sizeof(GPUParticleFrame));
        const VkDrawIndirectCommand args{ sim_vertices, 0, 0, 0 };
        cl.update_buffer("Particle reset", *cl.graph->buffer("ParticleArgs"), &args, sizeof(args));
    };

    spawn_pass.name = "ParticleSpawn";
    spawn_pass.category = PASS_CATEGORY_EFFECTS;
    spawn_pass.setup = [](RenderGraph::Builder& b) {
        read_world(b);
        b.write_buffer("ParticleStates", COMPUTE, WRITE);
    };
    spawn_pass.execute = [this](RenderGraph::CommandList& cl) { _dispatch(cl, sim_spawn_pipe, "Particle spawn", sim_spawn); };

    update_pass.name = "ParticleUpdate";
    update_pass.category = PASS_CATEGORY_EFFECTS;
    update_pass.setup = [](RenderGraph::Builder& b) {
        read_world(b);
        b.write_buffer("ParticleStates", COMPUTE, READ | WRITE);
    };
    update_pass.execute = [this](RenderGraph::CommandList& cl) { _dispatch(cl, sim_update_pipe, "Particle update", ctx->view->frame.particle_draws.sim_count); };

}

Error ParticleFeature::create_resources()
{
    buffers.resize(ctx->dd->frame_count);
    capacities.assign(ctx->dd->frame_count, 0);
    _create_sim_passes();
    return Error::OK;
}

Error ParticleFeature::create_pipelines()
{
    spawn_pipe = _compute_pipeline(L"SHADERS_SIMULATION_PARTICLES_SPAWN_COMP", "simulation/particles/spawn.comp");
    update_pipe = _compute_pipeline(L"SHADERS_SIMULATION_PARTICLES_UPDATE_COMP", "simulation/particles/update.comp");
    return Error::OK;
}

void ParticleFeature::destroy_resources()
{
    ctx->dd->pipeline_free(spawn_pipe);
    ctx->dd->pipeline_free(update_pipe);
    if (states.buffer) ctx->dd->buffer_free(states);
    for (drivers::DeviceDriverVulkan::Buffer& b : buffers) {
        if (b.buffer) ctx->dd->buffer_free(b);
    }
    buffers.clear();
    capacities.clear();
}

void ParticleFeature::build(RenderGraph& g)
{
    if (!_upload(g.current_frame)) return;
    g.import_buffer("Particles", &buffers[g.current_frame], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    if (!ctx->view->frame.particle_draws.simulated) return;
    const ParticleProgramCache::Entry* program = ctx->resources->particle_programs.get(ctx->view->particle_sim.script);
    sim_spawn_pipe = program ? program->spawn : spawn_pipe;
    sim_update_pipe = program ? program->update : update_pipe;
    g.import_buffer("ParticleStates", &states, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
    g.add(&reset_pass);
    if (sim_spawn > 0) g.add(&spawn_pass);
    if (sim_spawned > 0) g.add(&update_pass);
}

}
