#include <core/rendering/resources/particle_program_cache.h>
#include <core/assets/particle_asset.h>
#include <utility>

namespace hh {

void ParticleProgramCache::initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count)
{
    dd = &r_dd;
    frame_count = p_frame_count;
}

void ParticleProgramCache::shutdown()
{
    clear();
    for (Retired& r : retired) dd->pipeline_free(r.pipeline);
    retired.clear();
}

void ParticleProgramCache::clear()
{
    for (auto& [guid, entry] : entries) _retire(entry);
    entries.clear();
}

void ParticleProgramCache::begin_frame(uint64_t p_frame)
{
    frame = p_frame;
    std::erase_if(retired, [&](Retired& r) {
        if (frame <= r.frame + frame_count) return false;
        dd->pipeline_free(r.pipeline);
        return true;
    });
}

void ParticleProgramCache::load(Guid p_guid, const std::filesystem::path& p_path)
{
    ParticleAsset asset;
    ParticleProgram program;
    if (asset.load_cooked(p_path, program) == Error::OK && !program.empty()) set(p_guid, std::move(program));
}

void ParticleProgramCache::set(Guid p_guid, ParticleProgram p_program)
{
    Entry& entry = entries[p_guid];
    _retire(entry);
    entry.program = std::move(p_program);
}

void ParticleProgramCache::unload(Guid p_guid)
{
    const auto it = entries.find(p_guid);
    if (it == entries.end()) return;
    _retire(it->second);
    entries.erase(it);
}

const ParticleProgramCache::Entry* ParticleProgramCache::find(Guid p_guid) const
{
    const auto it = entries.find(p_guid);
    return it == entries.end() ? nullptr : &it->second;
}

const ParticleProgramCache::Entry* ParticleProgramCache::get(Guid p_guid)
{
    const auto it = entries.find(p_guid);
    if (it == entries.end()) return nullptr;
    Entry& entry = it->second;
    if (!entry.built) {
        entry.built = true;
        entry.spawn = _pipeline(entry.program.spawn, "particle script spawn");
        entry.update = _pipeline(entry.program.update, "particle script update");
    }
    return entry.spawn.pipeline && entry.update.pipeline ? &entry : nullptr;
}

void ParticleProgramCache::_retire(Entry& r_entry)
{
    if (r_entry.spawn.pipeline) retired.push_back({ frame, r_entry.spawn });
    if (r_entry.update.pipeline) retired.push_back({ frame, r_entry.update });
    r_entry.spawn = {};
    r_entry.update = {};
    r_entry.built = false;
}

drivers::DeviceDriverVulkan::Pipeline ParticleProgramCache::_pipeline(const std::vector<uint32_t>& p_spirv, const char* p_name)
{
    VkShaderModule shader = dd->shader_create({ .spirv = p_spirv.data(), .spirv_size = p_spirv.size() * sizeof(uint32_t), .name = p_name });
    if (!shader) return {};
    const drivers::DeviceDriverVulkan::Pipeline pipeline = dd->compute_pipeline_create({ .compute_shader = shader, .name = p_name });
    dd->shader_free(shader);
    return pipeline;
}

}
