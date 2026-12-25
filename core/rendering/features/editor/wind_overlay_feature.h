#pragma once
#include <core/rendering/features/feature.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <cstdint>

namespace hh {

struct WindOverlayFeature : Feature
{
    static constexpr uint32_t GRID = 96;
    static constexpr uint32_t ARROW_VERTICES = 18;

    bool show = false;

    RenderGraph::Pass pass;
    drivers::DeviceDriverVulkan::Pipeline pipe;

    void _execute(RenderGraph::CommandList& cl);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
