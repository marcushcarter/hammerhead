#pragma once
#include <core/base/error.h>
#include <core/rendering/gpu/direct_light.h>
#include <drivers/vulkan/device_driver_vulkan.h>

namespace hh {

struct StudioLight
{
    static constexpr uint32_t SHADOW_SIZE = 1024;

    drivers::DeviceDriverVulkan::Image background;
    drivers::DeviceDriverVulkan::Image specular;
    drivers::DeviceDriverVulkan::Sampler sampler;
    vec4 harmonics[STUDIO_HARMONICS] = {};
    bool _loaded = false;
    bool _failed = false;

    Error _load(drivers::DeviceDriverVulkan& r_dd);
    bool ready(drivers::DeviceDriverVulkan& r_dd);
    void shutdown(drivers::DeviceDriverVulkan& r_dd);
    void apply(DirectLight& r_light, bool p_glasshouse, vec2 p_turn) const;
};

}
