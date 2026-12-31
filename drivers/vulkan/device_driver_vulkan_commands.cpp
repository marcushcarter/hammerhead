#include <drivers/vulkan/device_driver_vulkan.h>
#include <vulkan/vulkan.hpp>
#include <algorithm>

namespace hh::drivers {

/******************/
/**** COMMANDS ****/
/******************/

DeviceDriverVulkan::CommandPool DeviceDriverVulkan::command_pool_create(uint32_t p_queue_family_index, VkCommandBufferLevel p_buffer_level)
{
    VkCommandPoolCreateInfo cmd_pool_ci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    cmd_pool_ci.queueFamilyIndex = p_queue_family_index;
    cmd_pool_ci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

    CommandPool cmd_pool;
    cmd_pool.buffer_level = p_buffer_level;
    VkResult err = vkCreateCommandPool(device, &cmd_pool_ci, nullptr, &cmd_pool.command_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan command pool.");

    return cmd_pool;
}

void DeviceDriverVulkan::command_pool_free(CommandPool& r_cmd_pool)
{
    if (r_cmd_pool.command_pool) {
        vkDestroyCommandPool(device, r_cmd_pool.command_pool, nullptr);
        r_cmd_pool.command_pool = VK_NULL_HANDLE;
    }
}

Error DeviceDriverVulkan::command_pool_reset(CommandPool& r_cmd_pool)
{
    using enum Error;
    VkResult err = vkResetCommandPool(device, r_cmd_pool.command_pool, 0);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't reset Vulkan command pool.");
    return OK;
}

VkCommandBuffer DeviceDriverVulkan::command_buffer_create(CommandPool& p_cmd_pool)
{
    VkCommandBufferAllocateInfo cmd_buffer_ci{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    cmd_buffer_ci.commandPool = p_cmd_pool.command_pool;
    cmd_buffer_ci.level = p_cmd_pool.buffer_level;
    cmd_buffer_ci.commandBufferCount = 1;

    VkCommandBuffer cmd_buffer;
    VkResult err = vkAllocateCommandBuffers(device, &cmd_buffer_ci, &cmd_buffer);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, "Couldn't create Vulkan command buffer.");

    return cmd_buffer;
}

Error DeviceDriverVulkan::command_buffer_begin(VkCommandBuffer p_cmd_buffer, VkCommandBufferUsageFlags p_flags)
{
    using enum Error;
    VkCommandBufferBeginInfo begin_info{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    begin_info.flags = p_flags;
    VkResult err = vkBeginCommandBuffer(p_cmd_buffer, &begin_info);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't begin Vulkan command buffer.");
    return OK;
}

Error DeviceDriverVulkan::command_buffer_end(VkCommandBuffer p_cmd_buffer)
{
    using enum Error;
    VkResult err = vkEndCommandBuffer(p_cmd_buffer);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't end Vulkan command buffer.");
    return OK;
}

void DeviceDriverVulkan::command_render_set_viewport(VkCommandBuffer p_cmd, const std::vector<VkRect2D>& p_viewports)
{
    _command_render_set_viewport(p_cmd, p_viewports.data(), (uint32_t)p_viewports.size());
}

void DeviceDriverVulkan::command_render_set_viewport(VkCommandBuffer p_cmd, std::initializer_list<VkRect2D> p_viewports)
{
    _command_render_set_viewport(p_cmd, p_viewports.begin(), (uint32_t)p_viewports.size());
}

void DeviceDriverVulkan::_command_render_set_viewport(VkCommandBuffer p_cmd, const VkRect2D* p_rects, uint32_t p_count)
{
    constexpr uint32_t BATCH = 16;
    VkViewport viewports[BATCH];
    for (uint32_t first = 0; first < p_count; first += BATCH) {
        const uint32_t n = std::min(BATCH, p_count - first);
        for (uint32_t i = 0; i < n; i++) {
            const VkRect2D& r = p_rects[first + i];
            viewports[i] = { (float)r.offset.x, (float)r.offset.y, (float)r.extent.width, (float)r.extent.height, 0.0f, 1.0f };
        }
        vkCmdSetViewport(p_cmd, first, n, viewports);
    }
}

void DeviceDriverVulkan::command_render_set_scissor(VkCommandBuffer p_cmd, const std::vector<VkRect2D>& p_scissors)
{
    vkCmdSetScissor(p_cmd, 0, (uint32_t)p_scissors.size(), p_scissors.data());
}

void DeviceDriverVulkan::command_render_set_scissor(VkCommandBuffer p_cmd, std::initializer_list<VkRect2D> p_scissors)
{
    vkCmdSetScissor(p_cmd, 0, (uint32_t)p_scissors.size(), p_scissors.begin());
}

void DeviceDriverVulkan::command_bind_push_constants(const VkCommandBuffer& p_cmd, uint32_t p_size, void* r_data, uint32_t p_offset)
{
    vkCmdPushConstants(p_cmd, bindless_heap.pipeline_layout, VK_SHADER_STAGE_ALL, p_offset, p_size, r_data);
}

void DeviceDriverVulkan::command_render_draw(VkCommandBuffer p_cmd, uint32_t p_vertex_count, uint32_t p_instance_count, uint32_t p_base_vertex, uint32_t p_first_instance)
{
    vkCmdDraw(p_cmd, p_vertex_count, p_instance_count, p_base_vertex, p_first_instance);
}

void DeviceDriverVulkan::command_render_draw_indexed(VkCommandBuffer p_cmd, uint32_t p_index_count, uint32_t p_instance_count, uint32_t p_first_index, int32_t p_vertex_offset, uint32_t p_first_instance)
{
    vkCmdDrawIndexed(p_cmd, p_index_count, p_instance_count, p_first_index, p_vertex_offset, p_first_instance);
}

void DeviceDriverVulkan::command_render_draw_indexed_indirect(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride)
{
    vkCmdDrawIndexedIndirect(p_cmd, p_indirect_buffer.buffer, p_offset, p_draw_count, p_stride);
}

void DeviceDriverVulkan::command_render_draw_indexed_indirect_count(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset, const Buffer& p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride)
{
    vkCmdDrawIndexedIndirectCount(p_cmd, p_indirect_buffer.buffer, p_offset, p_count_buffer.buffer, p_count_buffer_offset, p_max_draw_count, p_stride);
}

void DeviceDriverVulkan::command_render_draw_indirect(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride)
{
    vkCmdDrawIndirect(p_cmd, p_indirect_buffer.buffer, p_offset, p_draw_count, p_stride);
}

void DeviceDriverVulkan::command_render_draw_indirect_count(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset, const Buffer& p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride)
{
    vkCmdDrawIndirectCount(p_cmd, p_indirect_buffer.buffer, p_offset, p_count_buffer.buffer, p_count_buffer_offset, p_max_draw_count, p_stride);
}

void DeviceDriverVulkan::command_render_draw_mesh_tasks(VkCommandBuffer p_cmd, uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups)
{
    functions.CmdDrawMeshTasksEXT(p_cmd, p_x_groups, p_y_groups, p_z_groups);
}

void DeviceDriverVulkan::command_render_draw_mesh_tasks_indirect(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset, uint32_t p_draw_count, uint32_t p_stride)
{
    functions.CmdDrawMeshTasksIndirectEXT(p_cmd, p_indirect_buffer.buffer, p_offset, p_draw_count, p_stride);
}

void DeviceDriverVulkan::command_render_draw_mesh_tasks_indirect_count(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset, const Buffer& p_count_buffer, uint64_t p_count_buffer_offset, uint32_t p_max_draw_count, uint32_t p_stride)
{
    functions.CmdDrawMeshTasksIndirectCountEXT(p_cmd, p_indirect_buffer.buffer, p_offset, p_count_buffer.buffer, p_count_buffer_offset, p_max_draw_count, p_stride);
}

/*********************/
/**** FRAMEBUFFER ****/
/*********************/

VkFramebuffer DeviceDriverVulkan::framebuffer_create(VkRenderPass p_render_pass, std::vector<VkImageView>& p_image_views, VkExtent2D p_extent)
{
    using enum Error;

    VkFramebufferCreateInfo framebuffer_ci{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    framebuffer_ci.renderPass = p_render_pass;
    framebuffer_ci.attachmentCount = (uint32_t)p_image_views.size();
    framebuffer_ci.pAttachments = p_image_views.data();
    framebuffer_ci.width = p_extent.width;
    framebuffer_ci.height = p_extent.height;
    framebuffer_ci.layers = 1;

    VkFramebuffer framebuffer;
    VkResult err = vkCreateFramebuffer(device, &framebuffer_ci, nullptr, &framebuffer);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, "Couldn't create Vulkan framebuffer.");

    return framebuffer;
}

void DeviceDriverVulkan::framebuffer_free(VkFramebuffer& r_framebuffer)
{
    if (r_framebuffer) {
        vkDestroyFramebuffer(device, r_framebuffer, nullptr);
        r_framebuffer = VK_NULL_HANDLE;
    }
}

/*********************/
/**** RENDER PASS ****/
/*********************/

VkRenderPass DeviceDriverVulkan::render_pass_create(const RenderPassCreateInfo& p_ci)
{
    using enum Error;

    std::vector<VkAttachmentDescription> descs(p_ci.attachments.size());
    std::vector<VkAttachmentReference> color_refs;
    VkAttachmentReference depth_ref{};
    bool has_depth = false;

    for (uint32_t i = 0; i < p_ci.attachments.size(); i++) {
        const RenderPassCreateInfo::Attachment& a = p_ci.attachments[i];
        VkAttachmentDescription& d = descs[i];
        d.format = a.format;
        d.samples = a.samples;
        d.loadOp = a.load_op;
        d.storeOp = a.store_op;
        d.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        d.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        d.initialLayout = a.initial_layout;
        d.finalLayout = a.final_layout;

        if (a.is_depth) {
            depth_ref = { i, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL };
            has_depth = true;
        } else {
            color_refs.push_back({ i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL });
        }
    }

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = (uint32_t)color_refs.size();
    subpass.pColorAttachments = color_refs.data();
    if (has_depth) subpass.pDepthStencilAttachment = &depth_ref;

    VkSubpassDependency default_dep{};
    default_dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    default_dep.dstSubpass = 0;
    default_dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    default_dep.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    default_dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    default_dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    const VkSubpassDependency* dep = p_ci.dependency ? p_ci.dependency : &default_dep;

    VkRenderPassCreateInfo render_pass_ci{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    render_pass_ci.attachmentCount = (uint32_t)descs.size();
    render_pass_ci.pAttachments = descs.data();
    render_pass_ci.subpassCount = 1;
    render_pass_ci.pSubpasses = &subpass;
    render_pass_ci.dependencyCount = 1;
    render_pass_ci.pDependencies = dep;

    VkRenderPass render_pass;
    VkResult err = vkCreateRenderPass(device, &render_pass_ci, nullptr, &render_pass);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, "Couldn't create Vulkan render pass.");

    set_object_name(VK_OBJECT_TYPE_RENDER_PASS, (uint64_t)render_pass, p_ci.name);
    return render_pass;
}

void DeviceDriverVulkan::render_pass_free(VkRenderPass& r_render_pass)
{
    if (r_render_pass) {
        vkDestroyRenderPass(device, r_render_pass, nullptr);
        r_render_pass = VK_NULL_HANDLE;
    }
}

void DeviceDriverVulkan::command_begin_render_pass(VkCommandBuffer p_cmd, VkRenderPass p_render_pass, VkFramebuffer p_framebuffer, VkExtent2D p_extent, const std::vector<VkClearValue>& p_clear_values)
{
    VkRenderPassBeginInfo render_pass_bi{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    render_pass_bi.renderPass = p_render_pass;
    render_pass_bi.framebuffer = p_framebuffer;
    render_pass_bi.renderArea = { {0,0}, p_extent };
    render_pass_bi.clearValueCount = (uint32_t)p_clear_values.size();
    render_pass_bi.pClearValues = p_clear_values.data();
    vkCmdBeginRenderPass(p_cmd, &render_pass_bi, VK_SUBPASS_CONTENTS_INLINE);
}

void DeviceDriverVulkan::command_end_render_pass(VkCommandBuffer p_cmd)
{
    vkCmdEndRenderPass(p_cmd);
}

}
