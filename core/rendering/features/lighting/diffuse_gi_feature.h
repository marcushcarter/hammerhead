#pragma once
#include <core/rendering/features/feature.h>
#include <core/rendering/view/render_view.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <utility>
#include <vector>

namespace hh {

struct PersistentImages
{
    static bool fit(const RenderContext* p_ctx, drivers::DeviceDriverVulkan::Image& r_img, const char* p_name, uint32_t p_w, uint32_t p_h, VkFormat p_format, VkImageUsageFlags p_extra = 0)
    {
        if (r_img.image && r_img.extent.width == p_w && r_img.extent.height == p_h) return false;
        p_ctx->dd->retire(r_img);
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

    static void release(const RenderContext* p_ctx, drivers::DeviceDriverVulkan::Image& r_img)
    {
        if (r_img.image) p_ctx->dd->image_free(r_img);
        r_img = {};
    }
};

struct DiffuseGIFeature : Feature
{

    RenderGraph::Pass pass;
    drivers::DeviceDriverVulkan::Pipeline pipe;
    drivers::DeviceDriverVulkan::Image light[2];
    drivers::DeviceDriverVulkan::Image guide[2];
    drivers::DeviceDriverVulkan::Image color[2];
    uint32_t parity = 0;
    bool written = false;
    bool history_valid = false;

    bool _fit(RenderGraph& g);

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
