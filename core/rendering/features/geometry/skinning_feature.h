#pragma once
#include <core/rendering/features/feature.h>

namespace hh {

struct SkinningFeature : Feature
{
    static constexpr VkDeviceSize SKIN_WORK_HEADER_BYTES = 4 * sizeof(uint32_t);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;

private:
    uint32_t skin_work_capacity = 0;
    RenderGraph::Pass skin_select_pass;
    RenderGraph::Pass skin_vertices_pass;
    drivers::DeviceDriverVulkan::Pipeline skin_select_pipe;
    drivers::DeviceDriverVulkan::Pipeline skin_vertices_pipe;

    void _create_skin_select_pass();
    void _create_skin_vertices_pass();
};

}
