#pragma once

namespace hh {

struct RenderView;
struct RenderResources;
struct ProfilingSettings;
namespace drivers { struct DeviceDriverVulkan; struct ImGuiDriver; }

struct RenderContext
{
    drivers::DeviceDriverVulkan* dd = nullptr;
    drivers::ImGuiDriver* imgui = nullptr;
    RenderView* view = nullptr;
    RenderResources* resources = nullptr;
    const ProfilingSettings* profiling = nullptr;
};

}
