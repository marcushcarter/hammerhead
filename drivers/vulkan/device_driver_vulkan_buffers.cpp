#include <drivers/vulkan/device_driver_vulkan.h>
#include <vulkan/vulkan.hpp>
#include <cstring>

namespace hh::drivers {

/*****************/
/**** BUFFERS ****/
/*****************/

VkDeviceSize DeviceDriverVulkan::_next_power_of_2(VkDeviceSize v)
{
    if (v <= 1) return 1;
    --v;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    v |= v >> 32;
    return ++v;
}

DeviceDriverVulkan::Buffer DeviceDriverVulkan::buffer_create(const BufferCreateInfo& p_ci)
{
    ERR_FAIL_COND_V_MSG(!p_ci.device_local && !p_ci.host_visible, {}, "Buffer must be device_local, host_visible, or both.");
    ERR_FAIL_COND_V_MSG(p_ci.cpu_read && !p_ci.host_visible, {}, "cpu_read requires host_visible.");

    using enum Error;

    Buffer buffer;
    buffer.name = p_ci.name;

    buffer.device_local = p_ci.device_local;
    buffer.host_visible = p_ci.host_visible;
    buffer.cpu_read = p_ci.cpu_read;
    buffer.pool = p_ci.pool;

    VkBufferUsageFlags usage = p_ci.usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    buffer.usage = usage;

    VkDeviceSize alloc_size = p_ci.size ? p_ci.size : 1;

    VkBufferCreateInfo buffer_ci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    buffer_ci.size = alloc_size;
    buffer_ci.usage = usage;
    buffer_ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo alloc_ci{};
    alloc_ci.usage = VMA_MEMORY_USAGE_UNKNOWN;
    if (p_ci.device_local) alloc_ci.requiredFlags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    if (p_ci.host_visible) {
        alloc_ci.requiredFlags |= VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        alloc_ci.flags |= VMA_ALLOCATION_CREATE_MAPPED_BIT;
        if (p_ci.cpu_read) {
            alloc_ci.requiredFlags |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            alloc_ci.flags |= VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
        } else {
            alloc_ci.preferredFlags |= VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            alloc_ci.flags |= VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        }
    }

    bool pooled = false;
    const uint32_t pool_type = _pool_memory_type(p_ci.pool);
    if (p_ci.pool != nullptr && pool_type != UINT32_MAX) {
        VkPhysicalDeviceMemoryProperties mem_props{};
        vkGetPhysicalDeviceMemoryProperties(physical_device, &mem_props);
        const VkMemoryPropertyFlags pool_flags = mem_props.memoryTypes[pool_type].propertyFlags;

        VkDeviceBufferMemoryRequirements dev_req{ VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS };
        dev_req.pCreateInfo = &buffer_ci;
        VkMemoryRequirements2 req2{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
        vkGetDeviceBufferMemoryRequirements(device, &dev_req, &req2);

        const bool bits_ok = (req2.memoryRequirements.memoryTypeBits & (1u << pool_type)) != 0;
        const bool props_ok = (pool_flags & alloc_ci.requiredFlags) == alloc_ci.requiredFlags;
        pooled = bits_ok && props_ok;
    }
    if (pooled) alloc_ci.pool = p_ci.pool;

    VmaAllocationInfo alloc_info{};
    VkResult err = vmaCreateBuffer(allocator, &buffer_ci, &alloc_ci, &buffer.buffer, &buffer.allocation, &alloc_info);
    if (err != VK_SUCCESS && pooled) {
        log_write("Device buffer pool exhausted for '%s', falling back to default allocator.", p_ci.name ? p_ci.name : "<unnamed>");
        alloc_ci.pool = nullptr;
        err = vmaCreateBuffer(allocator, &buffer_ci, &alloc_ci, &buffer.buffer, &buffer.allocation, &alloc_info);
    }
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan buffer.");

    buffer.capacity = alloc_size;
    buffer.size = p_ci.size;
    buffer.mapped = alloc_info.pMappedData;

    VkMemoryPropertyFlags mem_props = 0;
    vmaGetAllocationMemoryProperties(allocator, buffer.allocation, &mem_props);
    buffer.coherent = (mem_props & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;

    VkBufferDeviceAddressInfo addr_info{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
    addr_info.buffer = buffer.buffer;
    buffer.device_address = vkGetBufferDeviceAddress(device, &addr_info);

    set_object_name(VK_OBJECT_TYPE_BUFFER, (uint64_t)buffer.buffer, p_ci.name);
    return buffer;
}

void DeviceDriverVulkan::buffer_free(Buffer& r_buffer)
{
    if (r_buffer.buffer) {
        vmaDestroyBuffer(allocator, r_buffer.buffer, r_buffer.allocation);
        r_buffer.buffer = VK_NULL_HANDLE;
        r_buffer.allocation = nullptr;
    }
    r_buffer.mapped = nullptr;
    r_buffer.device_address = 0;
    r_buffer.state = {};
}

Error DeviceDriverVulkan::buffer_ensure_capacity(Buffer& r_buffer, VkDeviceSize p_size)
{
    using enum Error;

    if (r_buffer.capacity >= p_size) {
        r_buffer.size = p_size;
        return OK;
    }

    VkDeviceSize new_cap = _next_power_of_2(p_size);

    BufferCreateInfo buffer_ci{};
    buffer_ci.size = new_cap;
    buffer_ci.usage = r_buffer.usage;
    buffer_ci.device_local = r_buffer.device_local;
    buffer_ci.host_visible = r_buffer.host_visible;
    buffer_ci.cpu_read = r_buffer.cpu_read;
    buffer_ci.pool = r_buffer.pool;
    buffer_ci.name = r_buffer.name;

    Buffer fresh = buffer_create(buffer_ci);
    ERR_FAIL_COND_V_MSG(!fresh.buffer, FAILED, "Buffer ensure capacity reallocation failed.");
    fresh.size = p_size;

    buffer_free(r_buffer);
    r_buffer = fresh;
    return OK;
}

Error DeviceDriverVulkan::buffer_update(Buffer& r_buffer, const void* p_data, VkDeviceSize p_size, VkDeviceSize p_offset)
{
    using enum Error;
    ERR_FAIL_COND_V_MSG(!r_buffer.mapped, FAILED, "Cannot update a non-host-visible buffer.");
    ERR_FAIL_COND_V_MSG(p_offset + p_size > r_buffer.capacity, FAILED, "Buffer update of of range.");
    memcpy(static_cast<uint8_t*>(r_buffer.mapped) + p_offset, p_data, p_size);
    return OK;
}

Error DeviceDriverVulkan::buffer_flush(Buffer& r_buffer, VkDeviceSize p_offset, VkDeviceSize p_size)
{
    using enum Error;
    if (r_buffer.coherent || !r_buffer.allocation) return OK;
    VkResult err = vmaFlushAllocation(allocator, r_buffer.allocation, p_offset, p_size);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't flush buffer allocation.");
    return OK;
}

Error DeviceDriverVulkan::buffer_invalidate(Buffer& r_buffer, VkDeviceSize p_offset, VkDeviceSize p_size)
{
    using enum Error;
    if (r_buffer.coherent || !r_buffer.allocation) return OK;
    VkResult err = vmaInvalidateAllocation(allocator, r_buffer.allocation, p_offset, p_size);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't invalidate buffer allocation.");
    return OK;
}

void DeviceDriverVulkan::command_bind_index_buffer(VkCommandBuffer p_cmd, VkBuffer p_buffer, VkDeviceSize p_offset, VkIndexType p_index_type)
{
    vkCmdBindIndexBuffer(p_cmd, p_buffer, p_offset, p_index_type);
}

void DeviceDriverVulkan::command_copy_buffer(VkCommandBuffer p_cmd, const Buffer& p_src, const Buffer& p_dst, VkDeviceSize p_size, VkDeviceSize p_src_offset, VkDeviceSize p_dst_offset)
{
    VkBufferCopy region{};
    region.srcOffset = p_src_offset;
    region.dstOffset = p_dst_offset;
    region.size = p_size;
    vkCmdCopyBuffer(p_cmd, p_src.buffer, p_dst.buffer, 1, &region);
}

void DeviceDriverVulkan::command_fill_buffer(VkCommandBuffer p_cmd, const Buffer& p_buffer, uint32_t p_value, VkDeviceSize p_offset, VkDeviceSize p_size)
{
    vkCmdFillBuffer(p_cmd, p_buffer.buffer, p_offset, p_size, p_value);
}

void DeviceDriverVulkan::command_update_buffer(VkCommandBuffer p_cmd, const Buffer& p_buffer, const void* p_data, VkDeviceSize p_size, VkDeviceSize p_offset)
{
    vkCmdUpdateBuffer(p_cmd, p_buffer.buffer, p_offset, p_size, p_data);
}

Error DeviceDriverVulkan::buffer_upload_batch(const BufferUpload* p_uploads, uint32_t p_count)
{
    using enum Error;
    if (p_count == 0) return OK;

    VkDeviceSize total = 0;
    for (uint32_t i = 0; i < p_count; i++) total += p_uploads[i].size;
    if (total == 0) return OK;

    BufferCreateInfo staging_ci{};
    staging_ci.size = total;
    staging_ci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    staging_ci.device_local = false;
    staging_ci.host_visible = true;
    staging_ci.pool = upload_pool;
    staging_ci.name = "buffer_upload_staging";
    Buffer staging = buffer_create(staging_ci);
    ERR_FAIL_COND_V_MSG(!staging.buffer, FAILED, "Couldn't create upload staging buffer.");

    std::vector<VkDeviceSize> src_offsets(p_count);
    VkDeviceSize src_off = 0;
    for (uint32_t i = 0; i < p_count; i++) {
        src_offsets[i] = src_off;
        buffer_update(staging, p_uploads[i].data, p_uploads[i].size, src_off);
        src_off += p_uploads[i].size;
    }
    buffer_flush(staging, 0, total);

    CommandPool pool = command_pool_create(cd->graphics_queue_family, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    VkCommandBuffer cmd = command_buffer_create(pool);
    command_buffer_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

    for (uint32_t i = 0; i < p_count; i++) command_copy_buffer(cmd, staging, *p_uploads[i].dst, p_uploads[i].size, src_offsets[i], p_uploads[i].offset);

    VkMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cmd, &dep);

    command_buffer_end(cmd);

    const bool submitted = upload_submit(cmd) == OK;

    command_pool_free(pool);
    buffer_free(staging);
    ERR_FAIL_COND_V_MSG(!submitted, FAILED, "Buffer upload submit failed.");

    for (uint32_t i = 0; i < p_count; i++) {
        p_uploads[i].dst->state.stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        p_uploads[i].dst->state.access = VK_ACCESS_2_SHADER_READ_BIT;
    }
    return OK;
}

Error DeviceDriverVulkan::buffer_copy_batch(const BufferCopy* p_copies, uint32_t p_count)
{
    using enum Error;
    if (p_count == 0) return OK;

    CommandPool pool = command_pool_create(cd->graphics_queue_family, VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    VkCommandBuffer cmd = command_buffer_create(pool);
    command_buffer_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

    for (uint32_t i = 0; i < p_count; i++)
        command_copy_buffer(cmd, *p_copies[i].src, *p_copies[i].dst, p_copies[i].size, p_copies[i].src_offset, p_copies[i].dst_offset);

    VkMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cmd, &dep);

    command_buffer_end(cmd);

    const bool submitted = upload_submit(cmd) == OK;

    command_pool_free(pool);
    ERR_FAIL_COND_V_MSG(!submitted, FAILED, "Buffer copy submit failed.");

    for (uint32_t i = 0; i < p_count; i++) p_copies[i].dst->state.stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    return OK;
}

void DeviceDriverVulkan::command_copy_image_to_buffer(VkCommandBuffer p_cmd, const Image& p_image, const Buffer& p_buffer, VkExtent2D p_extent)
{
    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    region.imageOffset = { 0, 0, 0 };
    region.imageExtent = { p_extent.width, p_extent.height, 1 };
    vkCmdCopyImageToBuffer(p_cmd, p_image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p_buffer.buffer, 1, &region);
}

DeviceDriverVulkan::BufferRing DeviceDriverVulkan::buffer_ring_create(const BufferCreateInfo& p_ci, uint32_t p_frame_count)
{
    using enum Error;
    BufferRing ring;
    for (uint32_t i = 0; i < p_frame_count; i++) {
        ring.buffers.push_back(buffer_create(p_ci));
    }
    return ring;
}

void DeviceDriverVulkan::buffer_ring_free(BufferRing& r_buffer_ring)
{
    for (Buffer& b : r_buffer_ring.buffers) {
        buffer_free(b);
    }
    r_buffer_ring.buffers.clear();
}

}
