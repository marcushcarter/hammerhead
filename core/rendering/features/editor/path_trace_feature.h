#pragma once
#include <core/rendering/features/feature.h>
#include <core/rendering/gpu/material.h>
#include <cstdint>

namespace hh {

struct PathTraceFeature : Feature
{
    static constexpr const char* OUTPUT_NAME = "PathTraceOutput";

    struct Geometry {
        VkDeviceAddress nodes = 0;
        VkDeviceAddress triangles = 0;
        VkDeviceAddress attributes = 0;
    };

    drivers::DeviceDriverVulkan::Image* output = nullptr;
    Geometry geometry;
    GPUMaterial material{};
    uint32_t sample_count = 1;

    RenderGraph::Pass pass;
    drivers::DeviceDriverVulkan::Pipeline pipe;
    drivers::DeviceDriverVulkan::Sampler sampler;

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
    void _execute(RenderGraph::CommandList& cl);
};

}
