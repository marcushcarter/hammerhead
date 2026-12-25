#pragma once
#include <core/base/error.h>
#include <drivers/vulkan/device_driver_vulkan.h>

namespace hh {

struct WindNoise
{
    static constexpr uint32_t SIZE = 256;
    static constexpr uint32_t OCTAVES = 3;

    drivers::DeviceDriverVulkan::Image image;
    drivers::DeviceDriverVulkan::Sampler sampler;

    Error initialize(drivers::DeviceDriverVulkan& r_dd);
    void shutdown(drivers::DeviceDriverVulkan& r_dd);
};

}
