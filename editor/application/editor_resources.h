#pragma once
#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/base/error.h>
#include <string>

namespace hh {

struct EditorResources
{
    drivers::DeviceDriverVulkan* dd = nullptr;
    drivers::DeviceDriverVulkan::Image icon_image;
    drivers::DeviceDriverVulkan::Image eye_presets;

    Error initialize(drivers::DeviceDriverVulkan& r_dd);
    void shutdown();
};

}
