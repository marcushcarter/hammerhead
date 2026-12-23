#pragma once
#include <core/base/error.h>

namespace hh {

namespace drivers { struct DeviceDriverVulkan; }
struct Renderer;

struct ShaderWarmup
{
    static bool done(const drivers::DeviceDriverVulkan& p_dd);
    static Error run(Renderer& r_renderer);
};

}
