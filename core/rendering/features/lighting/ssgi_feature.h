#pragma once
#include <core/rendering/features/feature.h>
#include <core/rendering/render_view.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <utility>
#include <vector>

namespace hh {

struct PersistentImages
{
    std::vector<std::pair<uint64_t, drivers::DeviceDriverVulkan::Image>> retired;

    bool fit(const RenderContext* p_ctx, uint64_t p_epoch, drivers::DeviceDriverVulkan::Image& r_img, const char* p_name, uint32_t p_w, uint32_t p_h, VkFormat p_format, VkImageUsageFlags p_extra = 0)
    {
        if (r_img.image && r_img.extent.width == p_w && r_img.extent.height == p_h) return false;
        if (r_img.image) retired.emplace_back(p_epoch, std::move(r_img));
        r_img = {};
        drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
        ci.name = p_name;
        ci.format = p_format;
        ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | p_extra;
        ci.sizing = drivers::DeviceDriverVulkan::ImageCreateInfo::Sizing::FIXED;
        ci.fixed_width = p_w;
        ci.fixed_height = p_h;
        ci.pool = p_ctx->dd->image_persistent_pool;
        r_img = p_ctx->dd->image_create_dedicated(ci, { p_w, p_h });
        return true;
    }

    void collect(const RenderContext* p_ctx, uint64_t p_epoch, bool p_all)
    {
        for (size_t i = 0; i < retired.size();) {
            if (p_all || p_epoch >= retired[i].first + p_ctx->view->graph.frame_count) {
                p_ctx->dd->image_free(retired[i].second);
                retired[i] = std::move(retired.back());
                retired.pop_back();
            } else {
                ++i;
            }
        }
    }

    static void release(const RenderContext* p_ctx, drivers::DeviceDriverVulkan::Image& r_img)
    {
        if (r_img.image) p_ctx->dd->image_free(r_img);
        r_img = {};
    }
};

struct SsgiFeature : Feature
{
    static constexpr const char* LIGHT_NAMES[2] = { "SSGI_Light", "SSGI_LightPrev" };
    static constexpr const char* GUIDE_NAMES[2] = { "SSGI_Guide", "SSGI_GuidePrev" };
    static constexpr const char* COLOR_NAMES[2] = { "SceneColor", "PrevSceneColor" };

    RenderGraph::Pass pass;
    drivers::DeviceDriverVulkan::Pipeline pipe;
    drivers::DeviceDriverVulkan::Image light[2];
    drivers::DeviceDriverVulkan::Image guide[2];
    drivers::DeviceDriverVulkan::Image color[2];
    PersistentImages persistent;
    float exposure = 1.0f;
    float color_scale = 1.0f;
    uint32_t parity = 0;
    uint32_t frame = 0;
    bool written = false;
    bool history_valid = false;

    bool _fit(RenderGraph& g);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
