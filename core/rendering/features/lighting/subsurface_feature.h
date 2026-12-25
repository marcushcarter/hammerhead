#pragma once
#include <core/rendering/features/feature.h>
#include <drivers/vulkan/device_driver_vulkan.h>

namespace hh {

struct SubsurfaceFeature : Feature
{

    RenderGraph::Pass blur_pass;
    RenderGraph::Pass composite_pass;
    drivers::DeviceDriverVulkan::Pipeline blur_pipe;
    drivers::DeviceDriverVulkan::Pipeline composite_pipe;

    static void create_light(RenderGraph::Builder& b);

    void _create_pass(RenderGraph::Pass& r_pass, bool p_composite);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
