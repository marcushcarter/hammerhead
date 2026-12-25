#pragma once
#include <core/rendering/features/feature.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <cstdint>
#include <vector>

namespace hh {

struct ParticleFeature : Feature
{
    static constexpr const char* BUFFER = "Particles";
    static constexpr const char* STATES = "ParticleStates";
    static constexpr const char* DRAWN = "ParticleDrawn";
    static constexpr const char* ARGS = "ParticleArgs";
    static constexpr uint32_t GROUP_SIZE = 64;
    static constexpr VkDeviceSize MIN_BUFFER_SIZE = 64u * 1024;

    struct SimPush {
        VkDeviceAddress camera_addr;
        VkDeviceAddress wind_addr;
        VkDeviceAddress sim_addr;
        VkDeviceAddress states_addr;
        VkDeviceAddress drawn_addr;
        VkDeviceAddress args_addr;
        VkDeviceAddress sdf_addr;
        VkDeviceAddress terrain_addr;
        float screen_size[2];
        float px_per_unit;
        float min_radius_px;
        uint32_t hiz_index;
        uint32_t hiz_mips;
        uint32_t hiz_enabled;
        uint32_t _pad;
    };
    static_assert(sizeof(SimPush) <= drivers::DeviceDriverVulkan::BindlessHeap::PUSH_CONSTANT_SIZE);

    std::vector<drivers::DeviceDriverVulkan::Buffer> buffers;
    std::vector<VkDeviceSize> capacities;
    std::vector<uint8_t> bytes;

    struct SimFrame {
        drivers::DeviceDriverVulkan::Buffer drawn;
        drivers::DeviceDriverVulkan::Buffer args;
    };

    bool sim_active = false;
    uint64_t sim_id = 0;
    uint32_t sim_spawned = 0;
    uint32_t sim_spawn = 0;
    uint32_t sim_vertices = 0;
    VkDeviceSize sim_offset = 0;
    drivers::DeviceDriverVulkan::Buffer states;
    std::vector<SimFrame> sim_frames;

    RenderGraph::Pass reset_pass;
    RenderGraph::Pass spawn_pass;
    RenderGraph::Pass update_pass;
    drivers::DeviceDriverVulkan::Pipeline spawn_pipe;
    drivers::DeviceDriverVulkan::Pipeline update_pipe;

    bool _upload(uint32_t p_slot);
    bool _create_sim_buffers(uint32_t p_slot);
    void _create_sim_passes();
    void _dispatch(RenderGraph::CommandList& cl, const drivers::DeviceDriverVulkan::Pipeline& p_pipe, const char* p_name, uint32_t p_count);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
