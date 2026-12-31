#include <drivers/vulkan/device_driver_vulkan.h>
#include <vulkan/vulkan.hpp>

namespace hh::drivers {

/****************/
/**** MEMORY ****/
/****************/

uint32_t DeviceDriverVulkan::_pool_memory_type(VmaPool p_pool) const
{
    if (!p_pool) return UINT32_MAX;
    if (p_pool == image_transient_pool || p_pool == image_persistent_pool || p_pool == image_texture_pool) return image_device_type_index;
    if (p_pool == buffer_geometry_pool || p_pool == buffer_device_pool) return buffer_device_type_index;
    if (p_pool == buffer_bar_pool) return buffer_bar_type_index;
    if (p_pool == upload_pool) return upload_type_index;
    if (p_pool == readback_pool) return readback_type_index;
    return UINT32_MAX;
}

Error DeviceDriverVulkan::_allocator_pools_create()
{
    using enum Error;

    auto make_pool = [&](uint32_t type_index, const char* name, VmaPool* out) -> VkResult {
        VmaPoolCreateInfo ci{};
        ci.memoryTypeIndex = type_index;
        ci.blockSize = 0;
        ci.minBlockCount = 0;
        ci.maxBlockCount = 0;
        VkResult e = vmaCreatePool(allocator, &ci, out);
        if (e == VK_SUCCESS) vmaSetPoolName(allocator, *out, name);
        return e;
    };

    // ---- device-local images ----
    VkImageCreateInfo image_probe{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    image_probe.imageType = VK_IMAGE_TYPE_2D;
    image_probe.format = VK_FORMAT_R8G8B8A8_UNORM;
    image_probe.extent = { 1920, 1080, 1 };
    image_probe.mipLevels = 1;
    image_probe.arrayLayers = 1;
    image_probe.samples = VK_SAMPLE_COUNT_1_BIT;
    image_probe.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_probe.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    image_probe.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_probe.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo image_alloc{};
    image_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    image_alloc.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

    VkResult err = vmaFindMemoryTypeIndexForImageInfo(allocator, &image_probe, &image_alloc, &image_device_type_index);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't resolve memory type for image pools.");

    err = make_pool(image_device_type_index, "image_transient", &image_transient_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create transient image pool.");
    err = make_pool(image_device_type_index, "image_persistent", &image_persistent_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create persistent image pool.");
    err = make_pool(image_device_type_index, "image_texture", &image_texture_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create texture image pool.");

    // ---- device-local buffers ----
    VkBufferCreateInfo buffer_probe{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    buffer_probe.size = 1024 * 1024;
    buffer_probe.usage =
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
        VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
        VK_BUFFER_USAGE_TRANSFER_DST_BIT |
        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    buffer_probe.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo device_buf_alloc{};
    device_buf_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    device_buf_alloc.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

    err = vmaFindMemoryTypeIndexForBufferInfo(allocator, &buffer_probe, &device_buf_alloc, &buffer_device_type_index);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't resolve memory type for device buffer pools.");

    err = make_pool(buffer_device_type_index, "buffer_geometry", &buffer_geometry_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create geometry buffer pool.");
    err = make_pool(buffer_device_type_index, "buffer_device", &buffer_device_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create device buffer pool.");

    // ---- bar buffers ----
    VmaAllocationCreateInfo bar_alloc{};
    bar_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    bar_alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    bar_alloc.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;

    if (vmaFindMemoryTypeIndexForBufferInfo(allocator, &buffer_probe, &bar_alloc, &buffer_bar_type_index) == VK_SUCCESS) {
        err = make_pool(buffer_bar_type_index, "buffer_bar", &buffer_bar_pool);
        ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create BAR buffer pool.");
        bar_available = true;
    } else {
        buffer_bar_type_index = UINT32_MAX;
        bar_available = false;
        log_write("No DEVICE_LOCAL|HOST_VISIBLE memory type; BAR buffers fall back to upload pool.");
    }

    // ---- upload buffers ----
    VkBufferCreateInfo upload_probe = buffer_probe;
    upload_probe.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

    VmaAllocationCreateInfo upload_alloc{};
    upload_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    upload_alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    upload_alloc.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    err = vmaFindMemoryTypeIndexForBufferInfo(allocator, &upload_probe, &upload_alloc, &upload_type_index);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't resolve memory type for upload pool.");
    err = make_pool(upload_type_index, "upload", &upload_pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create upload pool.");

    // ---- readback buffers ----
    VkBufferCreateInfo readback_probe = buffer_probe;
    readback_probe.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

    VmaAllocationCreateInfo readback_alloc{};
    readback_alloc.usage = VMA_MEMORY_USAGE_AUTO;
    readback_alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
    readback_alloc.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;

    if (vmaFindMemoryTypeIndexForBufferInfo(allocator, &readback_probe, &readback_alloc, &readback_type_index) == VK_SUCCESS) {
        err = make_pool(readback_type_index, "readback", &readback_pool);
        ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create readback pool.");
    } else {
        readback_type_index = UINT32_MAX;
        log_write("No HOST_VISIBLE|HOST_CACHED memory type; readback pool unavailable.");
    }

    return OK;
}

void DeviceDriverVulkan::_allocator_pools_free()
{
    auto kill = [&](VmaPool& p) { if (p) { vmaDestroyPool(allocator, p); p = nullptr; } };
    kill(image_transient_pool);
    kill(image_persistent_pool);
    kill(image_texture_pool);
    kill(buffer_geometry_pool);
    kill(buffer_device_pool);
    kill(buffer_bar_pool);
    kill(upload_pool);
    kill(readback_pool);

    image_device_type_index = UINT32_MAX;
    buffer_device_type_index = UINT32_MAX;
    buffer_bar_type_index = UINT32_MAX;
    upload_type_index = UINT32_MAX;
    readback_type_index = UINT32_MAX;
    bar_available = false;
}

Error DeviceDriverVulkan::allocator_create()
{
    using enum Error;

    VmaAllocatorCreateInfo allocator_ci{};
    allocator_ci.physicalDevice = physical_device;
    allocator_ci.device = device;
    allocator_ci.instance = cd->instance_get();
    allocator_ci.vulkanApiVersion = VK_API_VERSION_1_3;
    if (/*buffer_device_address_support*/ true) {
        allocator_ci.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    }
    if (enabled_device_extension_names.contains(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) {
        allocator_ci.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
    }

    VkResult err = vmaCreateAllocator(&allocator_ci, &allocator);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create Vulkan memory allocator.");

    return _allocator_pools_create();
}

void DeviceDriverVulkan::allocator_free()
{
    if (allocator) {
        _allocator_pools_free();
        vmaDestroyAllocator(allocator);
        allocator = nullptr;
    }
}

/*****************/
/**** RETIRED ****/
/*****************/

void DeviceDriverVulkan::retire(Image& r_image)
{
    if (r_image.image) _retired.push_back({ .frame = _retire_frame, .image = r_image });
    r_image = {};
}

void DeviceDriverVulkan::retire(Buffer& r_buffer)
{
    if (r_buffer.buffer) _retired.push_back({ .frame = _retire_frame, .buffer = r_buffer });
    r_buffer = {};
}

void DeviceDriverVulkan::retire(Pipeline& r_pipeline)
{
    if (r_pipeline.pipeline) _retired.push_back({ .frame = _retire_frame, .pipeline = r_pipeline });
    r_pipeline = {};
}

void DeviceDriverVulkan::retire(VkImageView& r_view)
{
    if (r_view) _retired.push_back({ .frame = _retire_frame, .view = r_view });
    r_view = {};
}

void DeviceDriverVulkan::retire(VkFramebuffer& r_framebuffer)
{
    if (r_framebuffer) _retired.push_back({ .frame = _retire_frame, .framebuffer = r_framebuffer });
    r_framebuffer = {};
}

void DeviceDriverVulkan::_retired_free(Retired& r_retired)
{
    framebuffer_free(r_retired.framebuffer);
    if (r_retired.view) vkDestroyImageView(device, r_retired.view, nullptr);
    image_free(r_retired.image);
    buffer_free(r_retired.buffer);
    pipeline_free(r_retired.pipeline);
}

void DeviceDriverVulkan::retired_collect(uint64_t p_frame)
{
    _retire_frame = p_frame;
    std::erase_if(_retired, [&](Retired& r) {
        if (p_frame < r.frame + frame_count) return false;
        _retired_free(r);
        return true;
    });
}

void DeviceDriverVulkan::retired_flush()
{
    for (Retired& r : _retired) _retired_free(r);
    _retired.clear();
}

}
