#pragma once
#include <core/assets/guid.h>
#include <core/assets/particle_program.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <cstdint>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace hh {

struct ParticleProgramCache
{
    struct Entry {
        ParticleProgram program;
        drivers::DeviceDriverVulkan::Pipeline spawn;
        drivers::DeviceDriverVulkan::Pipeline update;
        bool built = false;
    };

    struct Retired {
        uint64_t frame = 0;
        drivers::DeviceDriverVulkan::Pipeline pipeline;
    };

    drivers::DeviceDriverVulkan* dd = nullptr;
    uint32_t frame_count = 1;
    uint64_t frame = 0;
    std::unordered_map<Guid, Entry> entries;
    std::vector<Retired> retired;

    void initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count);
    void shutdown();
    void clear();
    void begin_frame(uint64_t p_frame);

    void load(Guid p_guid, const std::filesystem::path& p_path);
    void set(Guid p_guid, ParticleProgram p_program);
    void unload(Guid p_guid);
    const Entry* find(Guid p_guid) const;
    const Entry* get(Guid p_guid);

    void _retire(Entry& r_entry);
    drivers::DeviceDriverVulkan::Pipeline _pipeline(const std::vector<uint32_t>& p_spirv, const char* p_name);
};

}
