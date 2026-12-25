#pragma once
#include <core/rendering/features/feature.h>
#include <core/rendering/gpu/material.h>
#include <cstdint>

namespace hh {

struct MaterialPreviewFeature : Feature
{

    struct MeshAddresses {
        VkDeviceAddress nodes = 0;
        VkDeviceAddress triangles = 0;
        VkDeviceAddress attributes = 0;
    };

    drivers::DeviceDriverVulkan::Image* output = nullptr;
    MeshAddresses mesh;
    GPUMaterial material{};
    uint32_t sample_count = 1;

    RenderGraph::Pass pass;
    drivers::DeviceDriverVulkan::Pipeline pipe;

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
    void _execute(RenderGraph::CommandList& cl);
};

}
