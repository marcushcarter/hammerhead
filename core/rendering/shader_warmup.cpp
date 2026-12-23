#include <core/rendering/shader_warmup.h>
#include <core/base/hash.h>
#include <core/io/embedded_resource.h>
#include <core/io/path.h>
#include <core/rendering/render_path/shader_warmup_render_path.h>
#include <core/rendering/renderer.h>
#include <drivers/windows/window_driver_win32.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace hh {

static constexpr uint32_t VIEW_SIZE = 64;

static BOOL CALLBACK _collect_shader(HMODULE, LPCWSTR, LPWSTR p_name, LONG_PTR p_names)
{
    if (!IS_INTRESOURCE(p_name) && std::wstring_view(p_name).starts_with(L"SHADERS_")) reinterpret_cast<std::vector<std::wstring>*>(p_names)->emplace_back(p_name);
    return TRUE;
}

static std::vector<std::wstring> _shader_names()
{
    std::vector<std::wstring> names;
    EnumResourceNamesW(nullptr, RT_RCDATA, _collect_shader, reinterpret_cast<LONG_PTR>(&names));
    return names;
}

static void _compile_all(drivers::DeviceDriverVulkan& r_dd)
{
    using Stage = drivers::DeviceDriverVulkan::ShaderStage;
    const std::vector<std::wstring> names = _shader_names();
    std::atomic<size_t> next = 0;
    const auto work = [&] {
        for (size_t i = next++; i < names.size(); i = next++) {
            const std::wstring& name = names[i];
            Stage stage;
            if (name.ends_with(L"_COMP")) stage = Stage::COMPUTE;
            else if (name.ends_with(L"_VERT")) stage = Stage::VERTEX;
            else if (name.ends_with(L"_FRAG")) stage = Stage::FRAGMENT;
            else continue;
            const EmbeddedResource::Blob blob = EmbeddedResource::load(name.c_str());
            const std::string label = drivers::WindowDriverWin32::wide_to_utf8(name);
            VkShaderModule module = r_dd.shader_create({ .stage = stage, .glsl = (const char*)blob.data, .glsl_size = blob.size, .name = label.c_str() });
            r_dd.shader_free(module);
        }
    };
    std::vector<std::thread> threads;
    const uint32_t count = std::max(2u, std::thread::hardware_concurrency()) - 1;
    for (uint32_t t = 0; t < count; t++) threads.emplace_back(work);
    for (std::thread& t : threads) t.join();
}

static uint64_t _key(const drivers::DeviceDriverVulkan& p_dd)
{
    uint64_t hash = HASH_FNV_OFFSET;
    for (const std::wstring& name : _shader_names()) {
        const EmbeddedResource::Blob blob = EmbeddedResource::load(name.c_str());
        hash = hash_fnv(std::string_view((const char*)name.data(), name.size() * sizeof(wchar_t)), hash);
        hash = hash_fnv(std::string_view((const char*)blob.data, blob.size), hash);
    }
    const VkPhysicalDeviceProperties& gpu = p_dd.physical_device_properties;
    const uint32_t ids[] = { gpu.vendorID, gpu.deviceID, gpu.driverVersion };
    hash = hash_fnv(std::string_view((const char*)ids, sizeof(ids)), hash);
    return hash_fnv(std::string_view((const char*)gpu.pipelineCacheUUID, VK_UUID_SIZE), hash);
}

static std::filesystem::path _stamp_path() { return Paths::shader_cache() / "warmup.stamp"; }

bool ShaderWarmup::done(const drivers::DeviceDriverVulkan& p_dd)
{
    std::error_code ec;
    if (!std::filesystem::exists(Paths::pipeline_cache() / "pipeline.bin", ec)) return false;
    std::ifstream f(_stamp_path(), std::ios::binary);
    uint64_t stored = 0;
    return f.read((char*)&stored, sizeof(stored)) && stored == _key(p_dd);
}

Error ShaderWarmup::run(Renderer& r_renderer)
{
    using enum Error;
    _compile_all(*r_renderer.dd);
    const std::unique_ptr<RenderView> view = std::make_unique<RenderView>();
    Error err = r_renderer.view_create(*view, VIEW_SIZE, VIEW_SIZE);
    ERR_FAIL_COND_V(err != OK, err);
    const std::unique_ptr<ShaderWarmupRenderPath> path = std::make_unique<ShaderWarmupRenderPath>();
    path->ctx = r_renderer.make_context(*view);
    err = path->create_resources();
    if (err == OK) path->destroy_resources();
    r_renderer.view_destroy(*view);
    ERR_FAIL_COND_V(err != OK, err);

    r_renderer.dd->pipeline_cache_save();
    const uint64_t key = _key(*r_renderer.dd);
    std::ofstream f(_stamp_path(), std::ios::binary | std::ios::trunc);
    f.write((const char*)&key, sizeof(key));
    return OK;
}

}
