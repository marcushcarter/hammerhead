#pragma once
#include <core/rendering/features/feature.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/rendering/gpu/material.h>

namespace hh {

struct DiffuseGIFeature;

struct LightingFeature : Feature
{
    static constexpr const char* IRRADIANCE_NAME = "Irradiance";

    RenderGraph::Pass lighting_pass;
    RenderGraph::Pass dev_pass;
    static constexpr uint32_t VARIANT_STUDIO = 1u << 0;
    static constexpr uint32_t VARIANT_TRACED = 1u << 1;
    static constexpr uint32_t VARIANTS = 4;

    drivers::DeviceDriverVulkan::Pipeline lighting_pipes[VARIANTS][SHADING_TILE_TYPES];
    drivers::DeviceDriverVulkan::Pipeline dev_pipe;
    uint32_t frame = 0;
    DiffuseGIFeature* diffuse = nullptr;

    void _create_lighting_pass();
    void _create_dev_pass();
    void _create_variant(uint32_t p_variant);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
