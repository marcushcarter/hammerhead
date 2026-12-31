#include <drivers/upscalers/upscaler_sdks.h>
#include <drivers/upscalers/upscaler_internal.h>
#include <core/base/error.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include <sl.h>
#include <sl_helpers_vk.h>
#include <sl_dlss.h>
#include <sl_dlss_g.h>
#ifdef _WIN32
#include <sl_security.h>
#endif
#include <algorithm>
#include <cstddef>

namespace hh::drivers {

static constexpr const char* SL_PROJECT_ID = "6d3c1a52-8f0e-4b7a-9c25-31e4f0b8d7a1";

static void _sl_log(sl::LogType p_type, const char* p_message)
{
    if (p_type == sl::LogType::eError) log_write("Streamline: %s", p_message);
}

/***************/
/**** LOAD *****/
/***************/

void UpscalerSdks::_load_streamline(const std::filesystem::path& p_dir)
{
    const std::filesystem::path path = p_dir / "sl.interposer.dll";
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;
#ifdef _WIN32
    if (!sl::security::verifyEmbeddedSignature(path.c_str())) {
        log_write("Streamline: sl.interposer.dll failed the signature check, NVIDIA features disabled.");
        return;
    }
#endif
    sl_module = _load(path);
    auto init = _proc<PFun_slInit>(sl_module, "slInit");
    auto requirements = _proc<PFun_slGetFeatureRequirements>(sl_module, "slGetFeatureRequirements");
    if (!init || !requirements) return;

    static const sl::Feature FEATURES[] = { sl::kFeatureDLSS, sl::kFeatureDLSS_RR, sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL };
    sl_plugin_dir = p_dir.wstring();
    const wchar_t* plugin_dirs[] = { sl_plugin_dir.c_str() };

    sl::Preferences pref{};
    pref.showConsole = false;
    pref.logLevel = sl::LogLevel::eDefault;
    pref.logMessageCallback = _sl_log;
    pref.pathsToPlugins = plugin_dirs;
    pref.numPathsToPlugins = 1;
    pref.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseManualHooking;
    pref.featuresToLoad = FEATURES;
    pref.numFeaturesToLoad = (uint32_t)std::size(FEATURES);
    pref.engine = sl::EngineType::eCustom;
    pref.engineVersion = "2.1";
    pref.projectId = SL_PROJECT_ID;
    pref.renderAPI = sl::RenderAPI::eVulkan;

    const sl::Result result = init(pref, sl::kSDKVersion);
    if (result != sl::Result::eOk) {
        log_write("Streamline: slInit failed (%d).", (int)result);
        return;
    }
    sl_initialized = true;

    for (sl::Feature feature : FEATURES) {
        sl::FeatureRequirements reqs{};
        if (requirements(feature, reqs) != sl::Result::eOk) continue;
        for (uint32_t i = 0; i < reqs.vkNumInstanceExtensions; i++) sl_instance_extensions.emplace_back(reqs.vkInstanceExtensions[i]);
        for (uint32_t i = 0; i < reqs.vkNumDeviceExtensions; i++) sl_device_extensions.emplace_back(reqs.vkDeviceExtensions[i]);
        for (uint32_t i = 0; i < reqs.vkNumFeatures12; i++) sl_features12.emplace_back(reqs.vkFeatures12[i]);
        for (uint32_t i = 0; i < reqs.vkNumFeatures13; i++) sl_features13.emplace_back(reqs.vkFeatures13[i]);
        sl_graphics_queues += reqs.vkNumGraphicsQueuesRequired;
        sl_compute_queues += reqs.vkNumComputeQueuesRequired;
    }
}

/***************/
/**** PROBE ****/
/***************/

void UpscalerSdks::_probe_streamline(const DeviceInfo& p_info)
{
    if (!sl_initialized || _vendor(p_info.physical_device) != NVIDIA_VENDOR_ID) return;
    auto set_info = _proc<PFun_slSetVulkanInfo>(sl_module, "slSetVulkanInfo");
    auto is_supported = _proc<PFun_slIsFeatureSupported>(sl_module, "slIsFeatureSupported");
    auto get_function = _proc<PFun_slGetFeatureFunction>(sl_module, "slGetFeatureFunction");
    if (!set_info || !is_supported || !get_function) return;

    sl::VulkanInfo info{};
    info.device = p_info.device;
    info.instance = p_info.instance;
    info.physicalDevice = p_info.physical_device;
    info.computeQueueIndex = p_info.compute_index;
    info.computeQueueFamily = p_info.compute_family;
    info.graphicsQueueIndex = p_info.graphics_index;
    info.graphicsQueueFamily = p_info.graphics_family;
    const sl::Result result = set_info(info);
    if (result != sl::Result::eOk) {
        log_write("Streamline: slSetVulkanInfo failed (%d).", (int)result);
        return;
    }

    sl::AdapterInfo adapter{};
    adapter.vkPhysicalDevice = p_info.physical_device;
    const auto supported = [&](sl::Feature p_feature) { return is_supported(p_feature, adapter) == sl::Result::eOk; };

    support.dlss = supported(sl::kFeatureDLSS);
    support.dlss_ray_reconstruction = supported(sl::kFeatureDLSS_RR);
    support.dlss_frame_gen = supported(sl::kFeatureDLSS_G);
    support.reflex = supported(sl::kFeatureReflex);

    if (support.dlss && get_function(sl::kFeatureDLSS, "slDLSSGetOptimalSettings", sl_dlss_get_optimal_settings) != sl::Result::eOk) sl_dlss_get_optimal_settings = nullptr;
    if (!sl_dlss_get_optimal_settings) support.dlss = false;

    if (support.dlss_frame_gen) {
        void* get_state = nullptr;
        sl::DLSSGState state{};
        if (get_function(sl::kFeatureDLSS_G, "slDLSSGGetState", get_state) == sl::Result::eOk && get_state &&
            reinterpret_cast<PFun_slDLSSGGetState*>(get_state)(sl::ViewportHandle(0u), state, nullptr) == sl::Result::eOk) {
            support.dlss_max_generated_frames = state.numFramesToGenerateMax;
        }
        support.dlss_max_generated_frames = std::max(support.dlss_max_generated_frames, 1u);
    }
}

/*********************/
/**** RESOLUTION *****/
/*********************/

bool UpscalerSdks::_dlss_render_size(Upscaler p_upscaler, UpscaleQuality p_quality, uint32_t p_width, uint32_t p_height, uint32_t& r_width, uint32_t& r_height) const
{
    auto get = reinterpret_cast<PFun_slDLSSGetOptimalSettings*>(sl_dlss_get_optimal_settings);
    if (!get) return false;

    static constexpr sl::DLSSMode MODES[] = { sl::DLSSMode::eDLAA, sl::DLSSMode::eMaxQuality, sl::DLSSMode::eBalanced, sl::DLSSMode::eMaxPerformance, sl::DLSSMode::eUltraPerformance };
    const bool latest = p_upscaler == Upscaler::DLSS45;
    const sl::DLSSPreset preset = latest ? sl::DLSSPreset::ePresetM : sl::DLSSPreset::ePresetK;

    sl::DLSSOptions options{};
    options.mode = MODES[(size_t)p_quality];
    options.outputWidth = p_width;
    options.outputHeight = p_height;
    options.dlaaPreset = preset;
    options.qualityPreset = preset;
    options.balancedPreset = preset;
    options.performancePreset = preset;
    options.ultraQualityPreset = preset;
    options.ultraPerformancePreset = latest ? sl::DLSSPreset::ePresetL : sl::DLSSPreset::ePresetK;

    sl::DLSSOptimalSettings settings{};
    if (get(options, settings) != sl::Result::eOk) return false;
    r_width = settings.optimalRenderWidth;
    r_height = settings.optimalRenderHeight;
    return true;
}

}
