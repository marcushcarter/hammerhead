#pragma once
#include <core/rendering/features/feature.h>
#include <core/rendering/features/lighting/gi_common.h>
#include <drivers/vulkan/device_driver_vulkan.h>

namespace hh {

struct SsgiFeature : Feature
{
    static constexpr const char* LIGHT_NAMES[2] = { "SSGI_Light", "SSGI_LightPrev" };
    static constexpr const char* GUIDE_NAMES[2] = { "SSGI_Guide", "SSGI_GuidePrev" };
    static constexpr const char* COLOR_NAMES[2] = { "SceneColor", "PrevSceneColor" };
    static constexpr const char* MASK_NAME = "SSGI_Mask";

    RenderGraph::Pass pass;
    drivers::DeviceDriverVulkan::Pipeline pipe;
    drivers::DeviceDriverVulkan::Image light[2];
    drivers::DeviceDriverVulkan::Image guide[2];
    drivers::DeviceDriverVulkan::Image color[2];
    GiPersistent persistent;
    float exposure = 1.0f;
    float color_scale = 1.0f;
    uint32_t parity = 0;
    uint32_t frame = 0;
    bool output_mask = false;
    bool written = false;
    bool history_valid = false;

    bool _fit(RenderGraph& g);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
