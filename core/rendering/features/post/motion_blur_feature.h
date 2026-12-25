#pragma once
#include <core/rendering/features/feature.h>
#include <drivers/vulkan/device_driver_vulkan.h>

namespace hh {

struct MotionBlurFeature : Feature
{
    static constexpr uint32_t TILE_DIVISOR = 45;
    static constexpr uint32_t MIN_TILE = 8;

    RenderGraph::Pass tile_pass;
    RenderGraph::Pass neighbor_pass;
    drivers::DeviceDriverVulkan::Pipeline tile_pipe;
    drivers::DeviceDriverVulkan::Pipeline neighbor_pipe;

    void _create_tile_pass();
    void _create_neighbor_pass();

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
