#pragma once
#include <drivers/upscalers/upscaler_sdks.h>
#include <core/io/path.h>
#include <SDL3/SDL_loadso.h>
#ifndef _WIN32
#define __declspec(m_attribute)
#endif

namespace hh::drivers {

static constexpr uint32_t NVIDIA_VENDOR_ID = 0x10DE;

static inline uint32_t _vendor(VkPhysicalDevice p_physical_device)
{
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(p_physical_device, &props);
    return props.vendorID;
}

static inline void* _load(const std::filesystem::path& p_path)
{
    std::error_code ec;
    return std::filesystem::exists(p_path, ec) ? SDL_LoadObject(path_to_utf8(p_path).c_str()) : nullptr;
}

template <typename T>
static inline T* _proc(void* p_module, const char* p_name)
{
    if (!p_module) return nullptr;
    return reinterpret_cast<T*>(SDL_LoadFunction(static_cast<SDL_SharedObject*>(p_module), p_name));
}

}
