#include <drivers/upscalers/upscaler_sdks.h>
#include <drivers/upscalers/upscaler_internal.h>
#include <core/base/error.h>
#include <xess/xess_vk.h>
#include <cstddef>

namespace hh::drivers {

/***************/
/**** PROBE ****/
/***************/

void UpscalerSdks::_probe_xess(const DeviceInfo& p_info)
{
    auto create = _proc<decltype(xessVKCreateContext)>(xess_module, "xessVKCreateContext");
    if (!create) return;
    xess_context_handle_t context = nullptr;
    const xess_result_t result = create(p_info.instance, p_info.physical_device, p_info.device, &context);
    if (result != XESS_RESULT_SUCCESS || !context) {
        log_write("Intel XeSS: not available on this GPU (%d).", (int)result);
        return;
    }
    xess_context = context;
    support.xess = true;
}

/*********************/
/**** RESOLUTION *****/
/*********************/

bool UpscalerSdks::_xess_render_size(UpscaleQuality p_quality, uint32_t p_width, uint32_t p_height, uint32_t& r_width, uint32_t& r_height) const
{
    auto get = _proc<decltype(xessGetOptimalInputResolution)>(xess_module, "xessGetOptimalInputResolution");
    if (!get || !xess_context) return false;

    static constexpr xess_quality_settings_t QUALITIES[] = { XESS_QUALITY_SETTING_AA, XESS_QUALITY_SETTING_QUALITY, XESS_QUALITY_SETTING_BALANCED, XESS_QUALITY_SETTING_PERFORMANCE, XESS_QUALITY_SETTING_ULTRA_PERFORMANCE };
    const xess_2d_t output{ p_width, p_height };
    xess_2d_t optimal{}, min_size{}, max_size{};
    if (get(static_cast<xess_context_handle_t>(xess_context), &output, QUALITIES[(size_t)p_quality], &optimal, &min_size, &max_size) != XESS_RESULT_SUCCESS) return false;
    r_width = optimal.x;
    r_height = optimal.y;
    return true;
}

}
