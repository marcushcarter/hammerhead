#include <drivers/upscalers/upscaler_sdks.h>
#include <drivers/upscalers/upscaler_internal.h>
#include <drivers/vulkan/submission_thread.h>
#include <core/base/error.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sl.h>
#include <sl_helpers_vk.h>
#include <sl_dlss.h>
#include <sl_dlss_g.h>
#include <xess/xess_vk.h>
#include <ffx_api.h>
#include <vk/ffx_api_vk.h>
#include <ffx_upscale.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>

namespace hh::drivers {

static constexpr float FALLBACK_RATIO[] = { 1.0f, 1.5f, 1.7f, 2.0f, 3.0f };

static std::wstring _module_dir()
{
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return {};
    const std::wstring full(path, n);
    const size_t slash = full.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : full.substr(0, slash + 1);
}

template <typename T>
static void _merge_bools(T& r_dst, const T& p_request, const T* p_supported, size_t p_offset)
{
    const size_t count = (sizeof(T) - p_offset) / sizeof(VkBool32);
    VkBool32* dst = reinterpret_cast<VkBool32*>(reinterpret_cast<uint8_t*>(&r_dst) + p_offset);
    const VkBool32* req = reinterpret_cast<const VkBool32*>(reinterpret_cast<const uint8_t*>(&p_request) + p_offset);
    const VkBool32* sup = p_supported ? reinterpret_cast<const VkBool32*>(reinterpret_cast<const uint8_t*>(p_supported) + p_offset) : nullptr;
    for (size_t i = 0; i < count; i++) {
        if (req[i] && (!sup || sup[i])) dst[i] = VK_TRUE;
    }
}

static constexpr size_t V11_OFFSET = offsetof(VkPhysicalDeviceVulkan11Features, storageBuffer16BitAccess);
static constexpr size_t V12_OFFSET = offsetof(VkPhysicalDeviceVulkan12Features, samplerMirrorClampToEdge);
static constexpr size_t V13_OFFSET = offsetof(VkPhysicalDeviceVulkan13Features, robustImageAccess);

void UpscalerSdks::merge_features(const FeatureRequest& p_request, const FeatureRequest& p_supported, VkPhysicalDeviceFeatures& r_core, VkPhysicalDeviceVulkan11Features& r_v11, VkPhysicalDeviceVulkan12Features& r_v12, VkPhysicalDeviceVulkan13Features& r_v13, VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT& r_mutable)
{
    _merge_bools(r_core, p_request.core, &p_supported.core, 0);
    _merge_bools(r_v11, p_request.v11, &p_supported.v11, V11_OFFSET);
    _merge_bools(r_v12, p_request.v12, &p_supported.v12, V12_OFFSET);
    _merge_bools(r_v13, p_request.v13, &p_supported.v13, V13_OFFSET);
    r_mutable.mutableDescriptorType = p_request.mutable_descriptor.mutableDescriptorType && p_supported.mutable_descriptor.mutableDescriptorType;
}

/***************/
/**** LOAD *****/
/***************/

void UpscalerSdks::load()
{
    const std::wstring dir = _module_dir();
    ffx_module = _load(dir, L"amd_fidelityfx_loader_vk.dll");
    ffx_query = reinterpret_cast<void*>(_proc<std::remove_pointer_t<PfnFfxQuery>>(ffx_module, "ffxQuery"));
    xess_module = _load(dir, L"libxess.dll");
    _load_streamline(dir);
    log_write("Upscaler SDKs: AMD FSR %s, Intel XeSS %s, NVIDIA Streamline %s",
        ffx_query ? "loaded" : "missing",
        xess_module ? "loaded" : "missing",
        sl_initialized ? "loaded" : "missing");
}

void UpscalerSdks::unload()
{
    device_destroying();
    if (sl_initialized) {
        if (auto shutdown = _proc<PFun_slShutdown>(sl_module, "slShutdown")) shutdown();
        sl_initialized = false;
    }
    for (void** module : { &sl_module, &xess_module, &ffx_module }) {
        if (*module) FreeLibrary(static_cast<HMODULE>(*module));
        *module = nullptr;
    }
    ffx_query = nullptr;
    sl_instance_extensions.clear();
    sl_device_extensions.clear();
    sl_features12.clear();
    sl_features13.clear();
    sl_graphics_queues = 0;
    sl_compute_queues = 0;
}

/*********************/
/**** VULKAN SETUP ***/
/*********************/

void UpscalerSdks::instance_extensions(std::vector<std::string>& r_extensions) const
{
    if (auto get = _proc<decltype(xessVKGetRequiredInstanceExtensions)>(xess_module, "xessVKGetRequiredInstanceExtensions")) {
        uint32_t count = 0;
        const char* const* names = nullptr;
        uint32_t min_api = 0;
        if (get(&count, &names, &min_api) == XESS_RESULT_SUCCESS) {
            for (uint32_t i = 0; i < count; i++) r_extensions.emplace_back(names[i]);
        }
    }
    r_extensions.insert(r_extensions.end(), sl_instance_extensions.begin(), sl_instance_extensions.end());
}

void UpscalerSdks::device_extensions(VkInstance p_instance, VkPhysicalDevice p_physical_device, std::vector<std::string>& r_extensions) const
{
    if (auto get = _proc<decltype(xessVKGetRequiredDeviceExtensions)>(xess_module, "xessVKGetRequiredDeviceExtensions")) {
        uint32_t count = 0;
        const char* const* names = nullptr;
        if (get(p_instance, p_physical_device, &count, &names) == XESS_RESULT_SUCCESS) {
            for (uint32_t i = 0; i < count; i++) r_extensions.emplace_back(names[i]);
        }
    }
    if (_vendor(p_physical_device) == NVIDIA_VENDOR_ID) r_extensions.insert(r_extensions.end(), sl_device_extensions.begin(), sl_device_extensions.end());
}

void UpscalerSdks::device_features(VkInstance p_instance, VkPhysicalDevice p_physical_device, FeatureRequest& r_request) const
{
    if ((!sl_features12.empty() || !sl_features13.empty()) && _vendor(p_physical_device) == NVIDIA_VENDOR_ID) {
        std::vector<const char*> names12, names13;
        for (const std::string& n : sl_features12) names12.push_back(n.c_str());
        for (const std::string& n : sl_features13) names13.push_back(n.c_str());
        const VkPhysicalDeviceVulkan12Features f12 = sl::getVkPhysicalDeviceVulkan12Features((uint32_t)names12.size(), names12.data());
        const VkPhysicalDeviceVulkan13Features f13 = sl::getVkPhysicalDeviceVulkan13Features((uint32_t)names13.size(), names13.data());
        _merge_bools(r_request.v12, f12, (const VkPhysicalDeviceVulkan12Features*)nullptr, V12_OFFSET);
        _merge_bools(r_request.v13, f13, (const VkPhysicalDeviceVulkan13Features*)nullptr, V13_OFFSET);
    }

    auto get = _proc<decltype(xessVKGetRequiredDeviceFeatures)>(xess_module, "xessVKGetRequiredDeviceFeatures");
    if (!get) return;
    void* chain = nullptr;
    if (get(p_instance, p_physical_device, &chain) != XESS_RESULT_SUCCESS) return;
    for (const VkBaseOutStructure* s = static_cast<const VkBaseOutStructure*>(chain); s; s = s->pNext) {
        switch (s->sType) {
            case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2:
                _merge_bools(r_request.core, reinterpret_cast<const VkPhysicalDeviceFeatures2*>(s)->features, (const VkPhysicalDeviceFeatures*)nullptr, 0);
                break;
            case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES:
                _merge_bools(r_request.v11, *reinterpret_cast<const VkPhysicalDeviceVulkan11Features*>(s), (const VkPhysicalDeviceVulkan11Features*)nullptr, V11_OFFSET);
                break;
            case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES:
                _merge_bools(r_request.v12, *reinterpret_cast<const VkPhysicalDeviceVulkan12Features*>(s), (const VkPhysicalDeviceVulkan12Features*)nullptr, V12_OFFSET);
                break;
            case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES:
                _merge_bools(r_request.v13, *reinterpret_cast<const VkPhysicalDeviceVulkan13Features*>(s), (const VkPhysicalDeviceVulkan13Features*)nullptr, V13_OFFSET);
                break;
            case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT:
                if (reinterpret_cast<const VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT*>(s)->mutableDescriptorType) r_request.mutable_descriptor.mutableDescriptorType = VK_TRUE;
                break;
            default:
                log_write("XeSS: requested device feature struct %d is not merged.", (int)s->sType);
                break;
        }
    }
}

/***************/
/**** PROBE ****/
/***************/

void UpscalerSdks::device_created(const DeviceInfo& p_info)
{
    device = p_info.device;
    physical_device = p_info.physical_device;
    support = {};
    size_cache = {};
    if (p_info.compute_derivatives) _probe_fsr();
    else log_write("AMD FSR: disabled, GPU lacks compute shader derivatives.");
    _probe_xess(p_info);
    _probe_streamline(p_info);
    log_write("Upscalers: FSR 3 %s, FSR 4 %s, DLSS %s (RR %s, FG %s, max %u generated), XeSS %s, Reflex %s",
        support.fsr3 ? "yes" : "no",
        support.fsr4 ? "yes" : "no",
        support.dlss ? "yes" : "no",
        support.dlss_ray_reconstruction ? "yes" : "no",
        support.dlss_frame_gen ? "yes" : "no",
        support.dlss_max_generated_frames,
        support.xess ? "yes" : "no",
        support.reflex ? "yes" : "no");
}

void UpscalerSdks::device_destroying()
{
    _fsr_context_free();
    if (xess_context) {
        if (auto destroy = _proc<decltype(xessDestroyContext)>(xess_module, "xessDestroyContext")) destroy(static_cast<xess_context_handle_t>(xess_context));
        xess_context = nullptr;
    }
    if (sl_initialized && device) {
        if (auto shutdown = _proc<PFun_slShutdown>(sl_module, "slShutdown")) shutdown();
        sl_initialized = false;
    }
    sl_dlss_get_optimal_settings = nullptr;
    fsr3_version = 0;
    fsr4_version = 0;
    device = VK_NULL_HANDLE;
    physical_device = VK_NULL_HANDLE;
    support = {};
    size_cache = {};
}

/*********************/
/**** RESOLUTION *****/
/*********************/

bool UpscalerSdks::available(Upscaler p_upscaler) const
{
    switch (p_upscaler) {
        case Upscaler::OFF:
        case Upscaler::TAA: return true;
        case Upscaler::FSR3: return support.fsr3;
        case Upscaler::FSR4: return support.fsr4;
        case Upscaler::DLSS4:
        case Upscaler::DLSS45: return support.dlss;
        case Upscaler::XESS: return support.xess;
        default: return false;
    }
}

bool UpscalerSdks::render_size(Upscaler p_upscaler, UpscaleQuality p_quality, uint32_t p_width, uint32_t p_height, uint32_t& r_width, uint32_t& r_height) const
{
    if (p_upscaler == Upscaler::OFF || !available(p_upscaler) || p_quality >= UpscaleQuality::COUNT) return false;
    if (p_width == 0 || p_height == 0) return false;

    const SizeCache& c = size_cache;
    if (c.upscaler == p_upscaler && c.quality == p_quality && c.output_width == p_width && c.output_height == p_height) {
        r_width = c.width;
        r_height = c.height;
        return true;
    }

    uint32_t w = 0, h = 0;
    bool ok = false;
    switch (p_upscaler) {
        case Upscaler::FSR3: ok = _fsr_render_size(fsr3_version, p_quality, p_width, p_height, w, h); break;
        case Upscaler::FSR4: ok = _fsr_render_size(fsr4_version, p_quality, p_width, p_height, w, h); break;
        case Upscaler::DLSS4:
        case Upscaler::DLSS45: ok = _dlss_render_size(p_upscaler, p_quality, p_width, p_height, w, h); break;
        case Upscaler::XESS: ok = _xess_render_size(p_quality, p_width, p_height, w, h); break;
        default: break;
    }
    if (!ok || w == 0 || h == 0) {
        const float ratio = FALLBACK_RATIO[(size_t)p_quality];
        w = (uint32_t)std::lround((float)p_width / ratio);
        h = (uint32_t)std::lround((float)p_height / ratio);
    }
    w = std::clamp(w, 1u, p_width);
    h = std::clamp(h, 1u, p_height);

    size_cache = { p_upscaler, p_quality, p_width, p_height, w, h };
    r_width = w;
    r_height = h;
    return true;
}

/******************/
/**** DISPATCH ****/
/******************/

static float _halton(uint32_t p_index, uint32_t p_base)
{
    float f = 1.0f;
    float r = 0.0f;
    while (p_index > 0) {
        f /= (float)p_base;
        r += f * (float)(p_index % p_base);
        p_index /= p_base;
    }
    return r;
}

void UpscalerSdks::jitter(uint32_t p_index, uint32_t p_render_width, uint32_t p_display_width, float& r_x, float& r_y)
{
    const float ratio = p_render_width ? (float)p_display_width / (float)p_render_width : 1.0f;
    const uint32_t phases = std::max(1u, (uint32_t)(8.0f * ratio * ratio));
    const uint32_t i = (p_index % phases) + 1;
    r_x = _halton(i, 2) - 0.5f;
    r_y = _halton(i, 3) - 0.5f;
}

}
