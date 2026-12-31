#include <drivers/upscalers/upscaler_sdks.h>
#include <drivers/upscalers/upscaler_internal.h>
#include <drivers/vulkan/submission_thread.h>
#include <core/base/error.h>
#include <ffx_api.h>
#include <vk/ffx_api_vk.h>
#include <ffx_upscale.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>

namespace hh::drivers {

static constexpr uint32_t AMD_VENDOR_ID = 0x1002;

static void _ffx_message(uint32_t p_type, const wchar_t* p_message);

static bool _parse_version(const char* p_name, int& r_major, int& r_rank)
{
    if (!p_name) return false;
    const char* digits = std::strpbrk(p_name, "0123456789");
    if (!digits) return false;
    char* at = nullptr;
    r_major = (int)std::strtol(digits, &at, 10);
    const int minor = *at == '.' ? (int)std::strtol(at + 1, &at, 10) : 0;
    const int patch = *at == '.' ? (int)std::strtol(at + 1, &at, 10) : 0;
    r_rank = minor * 10000 + patch + 1;
    return true;
}

/***************/
/**** PROBE ****/
/***************/

bool UpscalerSdks::_fsr_context_test(uint64_t p_version, uint64_t* r_provider, std::string* r_name) const
{
    auto create = _proc<std::remove_pointer_t<PfnFfxCreateContext>>(ffx_module, "ffxCreateContext");
    auto destroy = _proc<std::remove_pointer_t<PfnFfxDestroyContext>>(ffx_module, "ffxDestroyContext");
    if (!create || !destroy) return false;

    ffxCreateContextDescUpscaleVersion version{};
    version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
    version.version = FFX_UPSCALER_VERSION;

    ffxOverrideVersion override_version{};
    override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    override_version.header.pNext = &version.header;
    override_version.versionId = p_version;

    ffxCreateBackendVKDesc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.header.pNext = p_version ? &override_version.header : &version.header;
    backend.deviceContext = { device, physical_device, vkGetDeviceProcAddr };

    ffxCreateContextDescUpscale desc{};
    desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    desc.header.pNext = &backend.header;
    desc.maxRenderSize = { 64, 64 };
    desc.maxUpscaleSize = { 128, 128 };
    desc.fpMessage = _ffx_message;

    ffxContext context = nullptr;
    const ffxReturnCode_t result = create(&context, &desc.header, nullptr);
    if (result != FFX_API_RETURN_OK) {
        log_write("AMD FSR: test context failed (%u).", result);
        return false;
    }
    if (r_provider || r_name) {
        ffxQueryGetProviderVersion provider{};
        provider.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
        if (auto query = reinterpret_cast<PfnFfxQuery>(ffx_query); query && query(&context, &provider.header) == FFX_API_RETURN_OK) {
            if (r_provider) *r_provider = provider.versionId;
            if (r_name && provider.versionName) *r_name = provider.versionName;
        }
    }
    destroy(&context, nullptr);
    return true;
}

void UpscalerSdks::_probe_fsr()
{
    auto query = reinterpret_cast<PfnFfxQuery>(ffx_query);
    if (!query) return;

    VkDeviceContext context{ device, physical_device, vkGetDeviceProcAddr };
    ffxQueryDescGetVersions versions{};
    versions.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    versions.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    versions.device = &context;
    uint64_t count = 0;
    versions.outputCount = &count;
    ffxReturnCode_t result = query(nullptr, &versions.header);
    log_write("AMD FSR: version query returned %u with %llu version(s).", result, (unsigned long long)count);

    int best3 = 0;
    int best4 = 0;
    if (result == FFX_API_RETURN_OK && count > 0) {
        std::vector<uint64_t> ids(count);
        std::vector<const char*> names(count);
        versions.versionIds = ids.data();
        versions.versionNames = names.data();
        result = query(nullptr, &versions.header);
        for (uint64_t i = 0; result == FFX_API_RETURN_OK && i < count; i++) {
            int major = 0, rank = 0;
            if (!_parse_version(names[i], major, rank)) continue;
            log_write("AMD FSR: found version %s", names[i]);
            if (major == 3 && rank > best3) { best3 = rank; fsr3_version = ids[i]; }
            if (major == 4 && rank > best4) { best4 = rank; fsr4_version = ids[i]; }
        }
    }

    if (best3 > 0) {
        support.fsr3 = _fsr_context_test(fsr3_version);
    } else {
        uint64_t provider = 0;
        std::string name;
        int major = 0, rank = 0;
        if (_fsr_context_test(0, &provider, &name) && _parse_version(name.c_str(), major, rank) && major == 3) {
            log_write("AMD FSR: default provider %s", name.c_str());
            fsr3_version = provider;
            support.fsr3 = true;
        }
    }
    support.fsr4 = best4 > 0 && _vendor(physical_device) == AMD_VENDOR_ID && _fsr_context_test(fsr4_version);
}

/*********************/
/**** RESOLUTION *****/
/*********************/

bool UpscalerSdks::_fsr_render_size(uint64_t p_version, UpscaleQuality p_quality, uint32_t p_width, uint32_t p_height, uint32_t& r_width, uint32_t& r_height) const
{
    auto query = reinterpret_cast<PfnFfxQuery>(ffx_query);
    if (!query) return false;

    ffxCreateBackendVKDesc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.deviceContext = { device, physical_device, vkGetDeviceProcAddr };

    ffxOverrideVersion override_version{};
    override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    override_version.header.pNext = &backend.header;
    override_version.versionId = p_version;

    ffxQueryDescUpscaleGetRenderResolutionFromQualityMode q{};
    q.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETRENDERRESOLUTIONFROMQUALITYMODE;
    q.header.pNext = &override_version.header;
    q.displayWidth = p_width;
    q.displayHeight = p_height;
    q.qualityMode = (uint32_t)p_quality;
    q.pOutRenderWidth = &r_width;
    q.pOutRenderHeight = &r_height;
    return query(nullptr, &q.header) == FFX_API_RETURN_OK;
}

/******************/
/**** DISPATCH ****/
/******************/

static void _ffx_message(uint32_t p_type, const wchar_t* p_message)
{
    log_write("AMD FSR %s: %ls", p_type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning", p_message);
}

static FfxApiResource _ffx_texture(const UpscalerSdks::Texture& p_texture, uint32_t p_state, bool p_uav)
{
    FfxApiResource r{};
    if (!p_texture.image) return r;
    r.resource = p_texture.image;
    r.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    r.description.format = ffxApiGetSurfaceFormatVK(p_texture.format);
    r.description.width = p_texture.width;
    r.description.height = p_texture.height;
    r.description.depth = 1;
    r.description.mipCount = 1;
    r.description.flags = FFX_API_RESOURCE_FLAGS_NONE;
    r.description.usage = FFX_API_RESOURCE_USAGE_READ_ONLY;
    if (p_uav) r.description.usage |= FFX_API_RESOURCE_USAGE_UAV;
    if (ffxApiIsDepthFormat(p_texture.format)) r.description.usage |= FFX_API_RESOURCE_USAGE_DEPTHTARGET;
    r.state = p_state;
    return r;
}

void UpscalerSdks::_fsr_context_free()
{
    if (!fsr_context) return;
    std::unique_lock<std::mutex> queue_lock;
    if (submission) {
        submission->drain();
        queue_lock = std::unique_lock(submission->queue_mutex);
    }
    if (device) vkDeviceWaitIdle(device);
    if (auto destroy = _proc<std::remove_pointer_t<PfnFfxDestroyContext>>(ffx_module, "ffxDestroyContext")) destroy(&fsr_context, nullptr);
    fsr_context = nullptr;
    fsr_context_version = 0;
    fsr_context_width = 0;
    fsr_context_height = 0;
}

bool UpscalerSdks::_fsr_context_ensure(uint64_t p_version, uint32_t p_width, uint32_t p_height)
{
    if (fsr_context && fsr_context_version == p_version && fsr_context_width == p_width && fsr_context_height == p_height) return true;
    _fsr_context_free();

    auto create = _proc<std::remove_pointer_t<PfnFfxCreateContext>>(ffx_module, "ffxCreateContext");
    if (!create || !device) return false;

    ffxCreateContextDescUpscaleVersion version{};
    version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
    version.version = FFX_UPSCALER_VERSION;

    ffxOverrideVersion override_version{};
    override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    override_version.header.pNext = &version.header;
    override_version.versionId = p_version;

    ffxCreateBackendVKDesc backend{};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.header.pNext = &override_version.header;
    backend.deviceContext = { device, physical_device, vkGetDeviceProcAddr };

    ffxCreateContextDescUpscale desc{};
    desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    desc.header.pNext = &backend.header;
    desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
    desc.maxRenderSize = { p_width, p_height };
    desc.maxUpscaleSize = { p_width, p_height };
    desc.fpMessage = _ffx_message;

    const ffxReturnCode_t result = create(&fsr_context, &desc.header, nullptr);
    if (result != FFX_API_RETURN_OK) {
        log_write("AMD FSR: context creation failed (%u).", result);
        fsr_context = nullptr;
        return false;
    }
    fsr_context_version = p_version;
    fsr_context_width = p_width;
    fsr_context_height = p_height;
    return true;
}

bool UpscalerSdks::dispatch(Upscaler p_upscaler, const Dispatch& p_dispatch)
{
    if (p_upscaler != Upscaler::FSR3 && p_upscaler != Upscaler::FSR4) return false;
    if (!available(p_upscaler) || !p_dispatch.cmd || !p_dispatch.color.image || !p_dispatch.output.image) return false;
    const uint64_t version = p_upscaler == Upscaler::FSR4 ? fsr4_version : fsr3_version;
    if (!_fsr_context_ensure(version, p_dispatch.output.width, p_dispatch.output.height)) return false;
    auto run = _proc<std::remove_pointer_t<PfnFfxDispatch>>(ffx_module, "ffxDispatch");
    if (!run) return false;

    ffxDispatchDescUpscale d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    d.commandList = p_dispatch.cmd;
    d.color = _ffx_texture(p_dispatch.color, FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    d.depth = _ffx_texture(p_dispatch.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    d.motionVectors = _ffx_texture(p_dispatch.motion, FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    d.output = _ffx_texture(p_dispatch.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, true);
    d.jitterOffset = { -p_dispatch.jitter_x, -p_dispatch.jitter_y };
    d.motionVectorScale = { p_dispatch.motion_scale_x, p_dispatch.motion_scale_y };
    d.renderSize = { p_dispatch.color.width, p_dispatch.color.height };
    d.upscaleSize = { p_dispatch.output.width, p_dispatch.output.height };
    d.enableSharpening = false;
    d.sharpness = 0.0f;
    d.frameTimeDelta = p_dispatch.frame_dt_ms;
    d.preExposure = p_dispatch.pre_exposure > 0.0f ? p_dispatch.pre_exposure : 1.0f;
    d.reset = p_dispatch.reset;
    d.cameraNear = p_dispatch.near_z;
    d.cameraFar = p_dispatch.far_z;
    d.cameraFovAngleVertical = p_dispatch.fov_y;
    d.viewSpaceToMetersFactor = 1.0f;
    d.flags = 0;

    const ffxReturnCode_t result = run(&fsr_context, &d.header);
    if (result != FFX_API_RETURN_OK) {
        log_write("AMD FSR: dispatch failed (%u).", result);
        return false;
    }
    return true;
}

}
