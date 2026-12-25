#pragma once
#include <core/rendering/features/feature.h>

namespace hh {

struct MaterialFeature : Feature
{
    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;

private:
    drivers::DeviceDriverVulkan::Sampler material_sampler;
    RenderGraph::Pass material_resolve_pass;
    drivers::DeviceDriverVulkan::Pipeline material_resolve_pipe;
    drivers::DeviceDriverVulkan::Pipeline material_resolve_skin_pipe;

    void _create_material_resolve_pass();
};

}
