#pragma once
#include <drivers/upscalers/upscaler_sdks.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace hh::drivers {

static constexpr uint32_t NVIDIA_VENDOR_ID = 0x10DE;

static inline uint32_t _vendor(VkPhysicalDevice p_physical_device)
{
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(p_physical_device, &props);
    return props.vendorID;
}

static inline bool _file_exists(const std::wstring& p_path)
{
    return GetFileAttributesW(p_path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

static inline void* _load(const std::wstring& p_dir, const wchar_t* p_name)
{
    const std::wstring path = p_dir + p_name;
    if (!_file_exists(path)) return nullptr;
    return LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

template <typename T>
static inline T* _proc(void* p_module, const char* p_name)
{
    if (!p_module) return nullptr;
    return reinterpret_cast<T*>(GetProcAddress(static_cast<HMODULE>(p_module), p_name));
}

}
