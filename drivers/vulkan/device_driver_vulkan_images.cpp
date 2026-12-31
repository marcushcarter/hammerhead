#include <drivers/vulkan/device_driver_vulkan.h>
#include <vulkan/vulkan.hpp>

namespace hh::drivers {

/****************/
/**** IMAGES ****/
/****************/

DeviceDriverVulkan::Image DeviceDriverVulkan::_image_create(const ImageCreateInfo& p_ci, VkExtent2D p_extent)
{
    using enum Error;

    Image image;
    image.extent = p_extent;
    image.format = p_ci.format;
    image.aspect= p_ci.aspect;
    image.mip_levels = p_ci.mip_levels;
    image.layers = p_ci.layers;
    image.depth = p_ci.depth;

    VkImageCreateInfo image_ci{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    image_ci.flags = 0;
    image_ci.imageType = p_ci.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    image_ci.format = p_ci.format;
    image_ci.extent = { p_extent.width, p_extent.height, p_ci.depth };
    image_ci.mipLevels = p_ci.mip_levels;
    image_ci.arrayLayers = p_ci.layers;
    image_ci.samples = p_ci.samples;
    image_ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_ci.usage = p_ci.usage;
    image_ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkResult err = vkCreateImage(device, &image_ci, nullptr, &image.image);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan image.");

    VkImageMemoryRequirementsInfo2 req_info{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2 };
    req_info.image = image.image;
    VkMemoryDedicatedRequirements ded{ VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };
    VkMemoryRequirements2 req2{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    req2.pNext = &ded;
    vkGetImageMemoryRequirements2(device, &req_info, &req2);

    image.mem_req = req2.memoryRequirements;
    image.requires_dedicated = ded.requiresDedicatedAllocation == VK_TRUE;
    image.prefers_dedicated = ded.prefersDedicatedAllocation == VK_TRUE;

    set_object_name(VK_OBJECT_TYPE_IMAGE, (uint64_t)image.image, p_ci.name);
    return image;
}

Error DeviceDriverVulkan::_image_bind(Image& r_image, VmaAllocation p_allocation)
{
    using enum Error;

    VkResult err = vmaBindImageMemory(allocator, p_allocation, r_image.image);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't bind VMA image memory.");

    r_image.allocation = p_allocation;
    return OK;
}

Error DeviceDriverVulkan::_image_create_view(Image& r_image)
{
    using enum Error;

    VkImageViewCreateInfo view_ci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    view_ci.image = r_image.image;
    view_ci.viewType = r_image.depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : (r_image.layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D);
    view_ci.format = r_image.format;
    view_ci.subresourceRange.aspectMask = r_image.aspect;
    view_ci.subresourceRange.baseMipLevel = 0;
    view_ci.subresourceRange.levelCount = r_image.mip_levels;
    view_ci.subresourceRange.baseArrayLayer = 0;
    view_ci.subresourceRange.layerCount = r_image.layers;
    if (r_image.format == VK_FORMAT_BC4_UNORM_BLOCK) view_ci.components = { VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ONE };

    VkResult err = vkCreateImageView(device, &view_ci, nullptr, &r_image.image_view);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create Vulkan image view.");

    return OK;
}

VkImageView DeviceDriverVulkan::_image_create_mip_view(const Image& p_image, uint32_t p_mip)
{
    VkImageViewCreateInfo ci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    ci.image = p_image.image;
    ci.viewType = p_image.depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    ci.format = p_image.format;
    ci.subresourceRange = { (VkImageAspectFlags)p_image.aspect, p_mip, 1, 0, 1 };
    VkImageView view = VK_NULL_HANDLE;
    vkCreateImageView(device, &ci, nullptr, &view);
    return view;
}

DeviceDriverVulkan::Image DeviceDriverVulkan::image_create_dedicated(const ImageCreateInfo& p_ci, VkExtent2D p_extent)
{
    using enum Error;

    Image image = _image_create(p_ci, p_extent);
    ERR_FAIL_COND_V(image.image == VK_NULL_HANDLE, {});

    VmaAllocationCreateInfo alloc_ci{};
    alloc_ci.usage = VMA_MEMORY_USAGE_UNKNOWN;
    alloc_ci.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

    const uint32_t pool_type = _pool_memory_type(p_ci.pool);
    const bool type_ok = pool_type != UINT32_MAX && (image.mem_req.memoryTypeBits & (1u << pool_type)) != 0;
    bool pooled = p_ci.pool != nullptr && type_ok && !image.requires_dedicated && !image.prefers_dedicated;

    if (pooled) alloc_ci.pool = p_ci.pool;
    else alloc_ci.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;

    VmaAllocation allocation = nullptr;
    VkResult err = vmaAllocateMemoryForImage(allocator, image.image, &alloc_ci, &allocation, nullptr);
    if (err != VK_SUCCESS && pooled) {
        log_write("Transient image pool exhausted for '%s', falling back to dedicated.", p_ci.name ? p_ci.name : "<unnamed>");
        alloc_ci.pool = nullptr;
        alloc_ci.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
        err = vmaAllocateMemoryForImage(allocator, image.image, &alloc_ci, &allocation, nullptr);
    }
    if (err != VK_SUCCESS) {
        vkDestroyImage(device, image.image, nullptr);
        ERR_FAIL_COND_V_MSG(true, {}, "Couldn't allocate image memory.");
    }

    Error e = _image_bind(image, allocation);
    if (e != OK) {
        vmaFreeMemory(allocator, allocation);
        vkDestroyImage(device, image.image, nullptr);
        ERR_FAIL_COND_V(true, {});
    }

    e = _image_create_view(image);
    if (e != OK) {
        image_free(image);
        ERR_FAIL_COND_V(true, {});
    }

    if (p_ci.usage & VK_IMAGE_USAGE_SAMPLED_BIT) {
        image.bindless_sampled = bindless_heap_alloc_sampled(image.image_view);
        if (image.bindless_sampled == UINT32_MAX) {
            image_free(image);
            ERR_FAIL_COND_V_MSG(true, {}, "Bindless sampled heap exhausted.");
        }
    }

    if (p_ci.usage & VK_IMAGE_USAGE_STORAGE_BIT) {
        image.mip_views.resize(image.mip_levels);
        image.mip_storage_slots.resize(image.mip_levels);
        for (uint32_t mm = 0; mm < image.mip_levels; mm++) {
            image.mip_views[mm] = _image_create_mip_view(image, mm);
            image.mip_storage_slots[mm] = bindless_heap_alloc_storage(image.mip_views[mm]);
            if (image.mip_storage_slots[mm] == UINT32_MAX) {
                image_free(image);
                ERR_FAIL_COND_V_MSG(true, {}, "Bindless storage heap exhausted.");
            }
        }
        image.bindless_storage = image.mip_storage_slots[0];
    }

    return image;
}

void DeviceDriverVulkan::image_free(Image& r_image)
{
    if (r_image.image_view) {
        vkDestroyImageView(device, r_image.image_view, nullptr);
        r_image.image_view = VK_NULL_HANDLE;
    }
    if (r_image.allocation) {
        vmaDestroyImage(allocator, r_image.image, r_image.allocation);
        r_image.image= VK_NULL_HANDLE;
        r_image.allocation = nullptr;
    }
    if (r_image.bindless_sampled != UINT32_MAX) {
        bindless_heap_free_sampled(r_image.bindless_sampled);
        r_image.bindless_sampled = UINT32_MAX;
    }
    if (r_image.bindless_storage != UINT32_MAX && r_image.mip_storage_slots.empty()) bindless_heap_free_storage(r_image.bindless_storage);
    r_image.bindless_storage = UINT32_MAX;
    for (uint32_t m = 0; m < (uint32_t)r_image.mip_views.size(); m++) {
        if (m < r_image.mip_storage_slots.size() && r_image.mip_storage_slots[m] != UINT32_MAX) bindless_heap_free_storage(r_image.mip_storage_slots[m]);
        if (r_image.mip_views[m]) vkDestroyImageView(device, r_image.mip_views[m], nullptr);
    }
    r_image.mip_views.clear();
    r_image.mip_storage_slots.clear();
    r_image.state = {};
}

void DeviceDriverVulkan::image_clear(Image& r_image, const VkClearColorValue& p_color)
{
    CommandPool pool = command_pool_create(cd->graphics_queue_family, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    VkCommandBuffer cmd = command_buffer_create(pool);
    command_buffer_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

    VkImageSubresourceRange range{};
    range.aspectMask = (VkImageAspectFlags)r_image.aspect;
    range.baseMipLevel = 0;
    range.levelCount = r_image.mip_levels;
    range.baseArrayLayer = 0;
    range.layerCount = r_image.layers;

    VkImageMemoryBarrier2 to_dst{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
    to_dst.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    to_dst.srcAccessMask = 0;
    to_dst.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
    to_dst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_dst.image = r_image.image;
    to_dst.subresourceRange = range;

    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &to_dst;
    vkCmdPipelineBarrier2(cmd, &dep);

    vkCmdClearColorImage(cmd, r_image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &p_color, 1, &range);

    command_buffer_end(cmd);

    upload_submit(cmd);
    command_pool_free(pool);

    r_image.state.layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    r_image.state.stage = VK_PIPELINE_STAGE_2_CLEAR_BIT;
    r_image.state.access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
}

DeviceDriverVulkan::Image DeviceDriverVulkan::image_create_texture(const void* p_rgba, uint32_t p_width, uint32_t p_height, const char* p_name)
{
    return image_create_volume(p_rgba, VK_FORMAT_R8G8B8A8_UNORM, 4, p_width, p_height, 1, p_name);
}

DeviceDriverVulkan::Image DeviceDriverVulkan::image_create_volume(const void* p_data, VkFormat p_format, uint32_t p_texel_bytes, uint32_t p_width, uint32_t p_height, uint32_t p_depth, const char* p_name)
{
    using enum Error;

    ImageCreateInfo ci{};
    ci.format = p_format;
    ci.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    ci.mip_levels = 1;
    ci.layers = 1;
    ci.depth = p_depth;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.pool = image_texture_pool;
    ci.name = p_name;

    Image image = image_create_dedicated(ci, { p_width, p_height });
    ERR_FAIL_COND_V(image.image == VK_NULL_HANDLE, {});

    const VkDeviceSize bytes = (VkDeviceSize)p_width * p_height * p_depth * p_texel_bytes;

    BufferCreateInfo staging_ci{};
    staging_ci.size = bytes;
    staging_ci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    staging_ci.device_local = false;
    staging_ci.host_visible = true;
    staging_ci.pool = upload_pool;
    staging_ci.name = "texture_staging";
    Buffer staging = buffer_create(staging_ci);
    ERR_FAIL_COND_V(!staging.buffer, {});
    buffer_update(staging, p_data, bytes, 0);
    buffer_flush(staging, 0, bytes);

    CommandPool pool = command_pool_create(cd->graphics_queue_family, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    VkCommandBuffer cmd = command_buffer_create(pool);
    command_buffer_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

    auto barrier = [&](VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
        VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        b.srcStageMask = ss; b.srcAccessMask = sa;
        b.dstStageMask = ds; b.dstAccessMask = da;
        b.oldLayout = from; b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image.image;
        b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dep);
    };

    barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

    VkBufferImageCopy region{};
    region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    region.imageExtent = { p_width, p_height, p_depth };
    vkCmdCopyBufferToImage(cmd, staging.buffer, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    command_buffer_end(cmd);
    if (upload_submit(cmd) != OK) {
        command_pool_free(pool);
        buffer_free(staging);
        image_free(image);
        ERR_FAIL_COND_V_MSG(true, {}, "Texture upload submit failed.");
    }

    image.state.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.state.stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    image.state.access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

    command_pool_free(pool);
    buffer_free(staging);

    return image;
}

static uint32_t _bc_block_bytes(VkFormat p_format)
{
    switch (p_format) {
        case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
        case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
        case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
        case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        case VK_FORMAT_BC4_SNORM_BLOCK:
        case VK_FORMAT_BC4_UNORM_BLOCK: return 8;
        case VK_FORMAT_BC5_UNORM_BLOCK: return 16;
        case VK_FORMAT_BC7_UNORM_BLOCK:
        case VK_FORMAT_BC7_SRGB_BLOCK:  return 16;
        case VK_FORMAT_R8_UNORM: return 1;
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_SRGB:
        case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32: return 4;
        default:                        return 16;
    }
}

static uint32_t _bc_block_size(VkFormat p_format)
{
    return p_format == VK_FORMAT_E5B9G9R9_UFLOAT_PACK32 || p_format == VK_FORMAT_R8G8B8A8_UNORM || p_format == VK_FORMAT_R8G8B8A8_SRGB || p_format == VK_FORMAT_R8_UNORM ? 1 : 4;
}

VkDeviceSize DeviceDriverVulkan::texture_mip_bytes(VkFormat p_format, uint32_t p_width, uint32_t p_height)
{
    const uint32_t block_size = _bc_block_size(p_format);
    return (VkDeviceSize)((p_width + block_size - 1) / block_size) * ((p_height + block_size - 1) / block_size) * _bc_block_bytes(p_format);
}

DeviceDriverVulkan::Image DeviceDriverVulkan::image_create_texture_mips(VkFormat p_format, uint32_t p_width, uint32_t p_height, uint32_t p_mip_count, const void* p_blocks, VkDeviceSize p_blocks_size, const char* p_name)
{
    using enum Error;

    const uint32_t mip_count = p_mip_count ? p_mip_count : 1;

    ImageCreateInfo ci{};
    ci.format = p_format;
    ci.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    ci.mip_levels = mip_count;
    ci.layers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.pool = image_texture_pool;
    ci.name = p_name;

    Image image = image_create_dedicated(ci, { p_width, p_height });
    ERR_FAIL_COND_V(image.image == VK_NULL_HANDLE, {});

    BufferCreateInfo staging_ci{};
    staging_ci.size = p_blocks_size;
    staging_ci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    staging_ci.device_local = false;
    staging_ci.host_visible = true;
    staging_ci.pool = upload_pool;
    staging_ci.name = "texture_bc_staging";
    Buffer staging = buffer_create(staging_ci);
    ERR_FAIL_COND_V(!staging.buffer, {});
    buffer_update(staging, p_blocks, p_blocks_size, 0);
    buffer_flush(staging, 0, p_blocks_size);

    std::vector<VkBufferImageCopy> regions(mip_count);
    VkDeviceSize offset = 0;
    uint32_t mw = p_width, mh = p_height;
    for (uint32_t m = 0; m < mip_count; ++m) {
        VkBufferImageCopy& r = regions[m];
        r = {};
        r.bufferOffset = offset;
        r.bufferRowLength = 0;
        r.bufferImageHeight = 0;
        r.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 };
        r.imageOffset = { 0, 0, 0 };
        r.imageExtent = { mw, mh, 1 };

        offset += texture_mip_bytes(p_format, mw, mh);
        mw = mw > 1 ? mw >> 1 : 1;
        mh = mh > 1 ? mh >> 1 : 1;
    }

    if (offset > p_blocks_size) {
        buffer_free(staging);
        image_free(image);
        ERR_FAIL_COND_V_MSG(true, {}, "Texture blob is smaller than its mip chain.");
    }
    if (offset != p_blocks_size)
        log_write("image_create_texture_mips: derived %llu != blob %llu for '%s'", (unsigned long long)offset, (unsigned long long)p_blocks_size, p_name ? p_name : "<unnamed>");

    CommandPool pool = command_pool_create(cd->graphics_queue_family, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    VkCommandBuffer cmd = command_buffer_create(pool);
    command_buffer_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

    auto barrier = [&](VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
        VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        b.srcStageMask = ss; b.srcAccessMask = sa;
        b.dstStageMask = ds; b.dstAccessMask = da;
        b.oldLayout = from; b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image.image;
        b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, mip_count, 0, 1 };
        VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dep);
    };

    barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    vkCmdCopyBufferToImage(cmd, staging.buffer, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, mip_count, regions.data());
    barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    command_buffer_end(cmd);
    if (upload_submit(cmd) != OK) {
        command_pool_free(pool);
        buffer_free(staging);
        image_free(image);
        ERR_FAIL_COND_V_MSG(true, {}, "Texture upload submit failed.");
    }

    image.state.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.state.stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    image.state.access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

    command_pool_free(pool);
    buffer_free(staging);

    return image;
}

/*****************/
/**** SAMPLER ****/
/*****************/

DeviceDriverVulkan::Sampler DeviceDriverVulkan::sampler_create(const SamplerCreateInfo& p_ci)
{
    using enum Error;

    VkSamplerCreateInfo sampler_ci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sampler_ci.magFilter = p_ci.filter;
    sampler_ci.minFilter = p_ci.filter;
    sampler_ci.addressModeU = p_ci.address_mode;
    sampler_ci.addressModeV = p_ci.address_mode;
    sampler_ci.addressModeW = p_ci.address_mode;
    sampler_ci.anisotropyEnable = p_ci.anisotropy > 1.0f;
    sampler_ci.maxAnisotropy = p_ci.anisotropy;
    sampler_ci.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    sampler_ci.unnormalizedCoordinates = false;
    sampler_ci.compareEnable = p_ci.compare;
    sampler_ci.compareOp = p_ci.compare_op;
    sampler_ci.mipmapMode = p_ci.mipmap_mode;
    sampler_ci.mipLodBias = 0.0f;
    sampler_ci.minLod = 0.0f;
    sampler_ci.maxLod = VK_LOD_CLAMP_NONE;

    Sampler sampler;
    VkResult err = vkCreateSampler(device, &sampler_ci, nullptr, &sampler.sampler);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan sampler.");

    sampler.bindless_sampler = bindless_heap_alloc_sampler(sampler.sampler);

    set_object_name(VK_OBJECT_TYPE_SAMPLER, (uint64_t)sampler.sampler, p_ci.name);
    return sampler;
}

void DeviceDriverVulkan::sampler_free(Sampler& r_sampler)
{
    if (r_sampler.sampler) {
        vkDestroySampler(device, r_sampler.sampler, nullptr);
        r_sampler.sampler = VK_NULL_HANDLE;
    }
    if (r_sampler.bindless_sampler != UINT32_MAX) {
        bindless_heap_free_sampler(r_sampler.bindless_sampler);
        r_sampler.bindless_sampler = UINT32_MAX;
    }
}

}
