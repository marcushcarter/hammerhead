#include <drivers/vulkan/device_driver_vulkan.h>
#include <vulkan/vulkan.hpp>
#include <algorithm>

namespace hh::drivers {

/*******************/
/**** SWAPCHAIN ****/
/*******************/

bool DeviceDriverVulkan::_determine_swapchain_format(ContextDriverVulkan::Surface* r_surface, VkSurfaceFormatKHR &r_surface_format)
{
    std::vector<VkSurfaceFormatKHR> surface_formats;
    uint32_t format_count = 0;
    VkResult err = vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, r_surface->surface, &format_count, nullptr);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, false, "Couldn't get Vulkan surface present modes.");

    surface_formats.resize(format_count);
    err = vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, r_surface->surface, &format_count, surface_formats.data());
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, false, "Couldn't get Vulkan surface present modes.");

    cd->surface_query_display();
    const VkSurfaceFormatKHR* hdr10 = nullptr;
    for (const auto& f : surface_formats) {
        const bool ten_bit = f.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || f.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32;
        if (ten_bit && f.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT) {
            hdr10 = &f;
            break;
        }
    }
    capabilities.presentation.hdr10 = hdr10 && r_surface->display_hdr;

    VkSurfaceFormatKHR surface_format = surface_formats[0];
    for (const auto& f : surface_formats) {
        if (f.format == VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            surface_format = f;
            break;
        }
    }
    if (r_surface->hdr && capabilities.presentation.hdr10) surface_format = *hdr10;
    r_surface_format = surface_format;

    return true;
}

void DeviceDriverVulkan::_swapchain_release()
{
    for (VkFramebuffer& fb : swapchain.framebuffers) {
        framebuffer_free(fb);
    }

    for (Image& img : swapchain.images) {
        if (img.image_view) vkDestroyImageView(device, img.image_view, nullptr);
        img.image_view = VK_NULL_HANDLE;
    }
    swapchain.images.clear();

    swapchain.image_index = UINT_MAX;

    if (swapchain.swapchain) {
        vkDestroySwapchainKHR(device, swapchain.swapchain, nullptr);
        swapchain.swapchain = VK_NULL_HANDLE;
    }

    for (VkSemaphore& sem : swapchain.present_semaphores) {
        semaphore_free(sem);
    }

    swapchain.present_semaphores.clear();
}

Error DeviceDriverVulkan::swapchain_create(ContextDriverVulkan::Surface* r_surface)
{
    using enum Error;
    ERR_FAIL_COND_V(!r_surface, FAILED);
    swapchain.surface = r_surface;

    VkSurfaceFormatKHR surface_format{};
    if (!_determine_swapchain_format(r_surface, surface_format)) {
        ERR_FAIL_COND_V_MSG(true, FAILED, "Vulkan surface did not return any valid formats.");
    } else {
        swapchain.format = surface_format.format;
        swapchain.color_space = surface_format.colorSpace;
    }
    _swapchain_render_pass();

    return OK;
}

void DeviceDriverVulkan::_swapchain_render_pass()
{
    if (swapchain.render_pass && swapchain.render_pass_format == swapchain.format) return;
    if (swapchain.render_pass) render_pass_free(swapchain.render_pass);
    RenderPassCreateInfo render_pass_ci{};
    render_pass_ci.name = "swapchain_render_pass";
    RenderPassCreateInfo::Attachment color_attachment;
    color_attachment.format = swapchain.format;
    color_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    color_attachment.load_op = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_attachment.store_op = VK_ATTACHMENT_STORE_OP_STORE;
    color_attachment.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    color_attachment.final_layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    color_attachment.is_depth = false;
    render_pass_ci.attachments.push_back(color_attachment);
    swapchain.render_pass = render_pass_create(render_pass_ci);
    swapchain.render_pass_format = swapchain.format;
}

Error DeviceDriverVulkan::swapchain_resize(uint32_t p_desired_framebuffer_count)
{
    using enum Error;

    VkSwapchainKHR old_swapchain = swapchain.swapchain;
    swapchain.swapchain = VK_NULL_HANDLE;
    _swapchain_release();

    ContextDriverVulkan::Surface* surface = (ContextDriverVulkan::Surface*)(swapchain.surface);
    VkSurfaceCapabilitiesKHR surface_capabilities = {};
    VkResult err = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, surface->surface, &surface_capabilities);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan surface capabilities.");

    if (!swapchain.swapchain) {
        if (surface_capabilities.currentExtent.width == 0xFFFFFFFF) {
            surface_capabilities.currentExtent.width = std::clamp(surface->width, surface_capabilities.minImageExtent.width, surface_capabilities.maxImageExtent.width);
            surface_capabilities.currentExtent.height = std::clamp(surface->height, surface_capabilities.minImageExtent.height, surface_capabilities.maxImageExtent.height);
        }
    }

    VkExtent2D extent;
    if (surface_capabilities.currentExtent.width == 0xFFFFFFFF) {
        extent.width = std::clamp(surface->width, surface_capabilities.minImageExtent.width, surface_capabilities.maxImageExtent.width);
        extent.height = std::clamp(surface->height, surface_capabilities.minImageExtent.height, surface_capabilities.maxImageExtent.height);
    } else {
        extent = surface_capabilities.currentExtent;
        surface->width = extent.width;
        surface->height = extent.height;
    }

    if (surface->width == 0 || surface->height == 0) {
        if (old_swapchain) vkDestroySwapchainKHR(device, old_swapchain, nullptr);
        return FAILED;
    }

    std::vector<VkPresentModeKHR> present_modes;
    uint32_t present_modes_count = 0;
    err = vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface->surface, &present_modes_count, nullptr);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan surface present modes.");

    present_modes.resize(present_modes_count);
    err = vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface->surface, &present_modes_count, present_modes.data());
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan surface present modes.");

    auto mode_name = [](VkPresentModeKHR p_mode) -> const char* {
        switch (p_mode) {
            case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
            case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
            case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
            case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
            default: return "OTHER";
        }
    };
    auto supported = [&](VkPresentModeKHR p_mode) {
        return std::find(present_modes.begin(), present_modes.end(), p_mode) != present_modes.end();
    };

    const VkPresentModeKHR off_order[] = { VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR };
    const VkPresentModeKHR fast_order[] = { VK_PRESENT_MODE_MAILBOX_KHR };
    const VkPresentModeKHR* order = nullptr;
    uint32_t order_count = 0;
    switch (surface->vsync_mode) {
        case VsyncMode::OFF: order = off_order; order_count = 2; break;
        case VsyncMode::FAST: order = fast_order; order_count = 1; break;
        case VsyncMode::ON: break;
    }

    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    for (uint32_t i = 0; i < order_count; i++) {
        if (supported(order[i])) { present_mode = order[i]; break; }
    }
    surface->present_mode = present_mode;

    char supported_str[96] = {};
    size_t len = 0;
    for (VkPresentModeKHR m : present_modes) {
        if (len >= sizeof(supported_str)) break;
        len += (size_t)std::snprintf(supported_str + len, sizeof(supported_str) - len, "%s ", mode_name(m));
    }

    uint32_t desired_swapchain_images = std::max(p_desired_framebuffer_count, surface_capabilities.minImageCount);
    if (surface_capabilities.maxImageCount > 0) {
        desired_swapchain_images = std::min(desired_swapchain_images, surface_capabilities.maxImageCount);
    }

    VkSurfaceFormatKHR surface_format{};
    if (!_determine_swapchain_format(surface, surface_format)) {
        ERR_FAIL_COND_V_MSG(true, FAILED, "Vulkan surface did not return any valid formats.");
    } else {
        swapchain.format = surface_format.format;
        swapchain.color_space = surface_format.colorSpace;
    }

    VkSwapchainCreateInfoKHR swap_ci{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    swap_ci.surface = surface->surface;
    swap_ci.minImageCount = desired_swapchain_images;
    swap_ci.imageFormat = swapchain.format;
    swap_ci.imageColorSpace = swapchain.color_space;
    swap_ci.imageExtent = extent;
    swap_ci.imageArrayLayers = 1;
    swap_ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    swap_ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    swap_ci.preTransform = surface_capabilities.currentTransform;
    swap_ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    swap_ci.presentMode = present_mode;
    swap_ci.clipped = VK_TRUE;
    swap_ci.oldSwapchain = old_swapchain;

    err = vkCreateSwapchainKHR(device, &swap_ci, nullptr, &swapchain.swapchain);
    if (old_swapchain) vkDestroySwapchainKHR(device, old_swapchain, nullptr);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create Vulkan swapchain.");

    uint32_t image_count = 0;
    err = vkGetSwapchainImagesKHR(device, swapchain.swapchain, &image_count, nullptr);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan swapchain images.");

    std::vector<VkImage> raw_images(image_count);
    err = vkGetSwapchainImagesKHR(device, swapchain.swapchain, &image_count, raw_images.data());
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan swapchain images.");

    VkImageViewCreateInfo view_ci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    view_ci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_ci.format = swapchain.format;
    view_ci.components.r = VK_COMPONENT_SWIZZLE_R;
    view_ci.components.g = VK_COMPONENT_SWIZZLE_G;
    view_ci.components.b = VK_COMPONENT_SWIZZLE_B;
    view_ci.components.a = VK_COMPONENT_SWIZZLE_A;
    view_ci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view_ci.subresourceRange.levelCount = 1;
    view_ci.subresourceRange.layerCount = 1;

    swapchain.images.resize(image_count);
    for (uint32_t i = 0; i < image_count; i++) {
        Image& img = swapchain.images[i];
        img = {};
        img.image = raw_images[i];
        img.format = swapchain.format;
        img.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        img.extent = extent;
        img.allocation = nullptr;
        img.state.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        img.state.stage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        img.state.access = 0;

        view_ci.image = img.image;
        err = vkCreateImageView(device, &view_ci, nullptr, &img.image_view);
        ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create Vulkan image view for swapchain image.");
    }

    _swapchain_render_pass();
    swapchain.framebuffers.resize(image_count);
    for (uint32_t i = 0; i < image_count; i++) {
        std::vector<VkImageView> attachments;
        attachments.push_back(swapchain.images[i].image_view);

        swapchain.framebuffers[i] = framebuffer_create(swapchain.render_pass, attachments, extent);
        ERR_FAIL_COND_V_MSG(!swapchain.framebuffers[i], FAILED, "Couldn't create swapchain framebuffer.");
    }

    VkSemaphore semaphore = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < image_count; i++) {
        semaphore = semaphore_create();
        swapchain.present_semaphores.push_back(semaphore);
    }

    swapchain.generation++;
    swapchain.surface->needs_resize = false;
    submission.swapchain_stale.store(false);
    return OK;
}

void DeviceDriverVulkan::swapchain_free()
{
    _swapchain_release();
    render_pass_free(swapchain.render_pass);
    swapchain.render_pass = VK_NULL_HANDLE;
    swapchain.render_pass_format = VK_FORMAT_UNDEFINED;
}

void DeviceDriverVulkan::swapchain_acquire_request(VkSemaphore p_signal_semaphore)
{
    SubmissionThread::Job job;
    job.kind = SubmissionThread::JobKind::ACQUIRE;
    job.swapchain = swapchain.swapchain;
    job.signal_semaphore = p_signal_semaphore;
    job.r_image_index = &swapchain.image_index;
    job.r_result = &swapchain.acquire_result;
    swapchain.acquire_ticket = submission.push(job);
}

Error DeviceDriverVulkan::swapchain_acquire_wait()
{
    using enum Error;
    submission.wait(swapchain.acquire_ticket);
    ERR_FAIL_COND_V_MSG(swapchain.acquire_result != VK_SUCCESS, FAILED, "Couldn't get next Vulkan swapchain image.");
    return OK;
}

Error DeviceDriverVulkan::swapchain_update()
{
    using enum Error;
    if (submission.swapchain_stale.exchange(false)) swapchain.surface->needs_resize = true;
    if (!swapchain.surface->needs_resize) return OK;
    device_wait_idle();
    return swapchain_resize(frame_count);
}

}
