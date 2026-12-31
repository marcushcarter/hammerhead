#include <drivers/vulkan/device_driver_vulkan.h>
#include <vulkan/vulkan.hpp>

namespace hh::drivers {

/****************/
/**** FENCES ****/
/****************/

VkFence DeviceDriverVulkan::fence_create(bool p_signaled)
{
    VkFenceCreateInfo fence_ci{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fence_ci.flags = p_signaled ? VK_FENCE_CREATE_SIGNALED_BIT : 0;

    VkFence fence;
    VkResult err = vkCreateFence(device, &fence_ci, nullptr, &fence);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, "Couldn't create Vulkan fence.");

    return fence;
}

void DeviceDriverVulkan::fence_free(VkFence& r_fence)
{
    if (r_fence) {
        vkDestroyFence(device, r_fence, nullptr);
        r_fence = VK_NULL_HANDLE;
    }
}

Error DeviceDriverVulkan::fence_wait(VkFence p_fence, uint64_t p_timeout)
{
    using enum Error;
    VkResult err = vkWaitForFences(device, 1, &p_fence, VK_TRUE, p_timeout);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't wait for Vulkan fence.");
    return OK;
}

Error DeviceDriverVulkan::fence_reset(VkFence p_fence)
{
    using enum Error;
    VkResult err = vkResetFences(device, 1, &p_fence);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't reset Vulkan fence.");
    return OK;
}

Error DeviceDriverVulkan::upload_submit(VkCommandBuffer p_cmd)
{
    using enum Error;
    VkFence fence = fence_create(false);
    if (!fence) return FAILED;

    VkResult result = VK_SUCCESS;
    SubmissionThread::Job job;
    job.kind = SubmissionThread::JobKind::UPLOAD;
    job.cmd = p_cmd;
    job.fence = fence;
    job.r_result = &result;
    submission.wait(submission.push(job));

    const Error err = result == VK_SUCCESS ? fence_wait(fence, UINT64_MAX) : FAILED;
    fence_free(fence);
    return err;
}

/********************/
/**** SEMAPHORES ****/
/********************/

VkSemaphore DeviceDriverVulkan::semaphore_create()
{
    VkSemaphoreCreateInfo semaphore_ci{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    semaphore_ci.pNext = nullptr;
    semaphore_ci.flags = 0;

    VkSemaphore semaphore;
    VkResult err = vkCreateSemaphore(device, &semaphore_ci, nullptr, &semaphore);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, "Couldn't create Vulkan semaphore.");

    return semaphore;
}

void DeviceDriverVulkan::semaphore_free(VkSemaphore& r_semaphore)
{
    if (r_semaphore) {
        vkDestroySemaphore(device, r_semaphore, nullptr);
        r_semaphore = VK_NULL_HANDLE;
    }
}

/***************/
/**** QUERY ****/
/***************/

bool DeviceDriverVulkan::timestamps_calibrate(uint64_t& r_gpu_ticks, int64_t& r_cpu_ticks, uint64_t& r_max_deviation)
{
    if (!timestamp_calibration) return false;

    VkCalibratedTimestampInfoEXT infos[2] = { { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_EXT }, { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_EXT } };
    infos[0].timeDomain = VK_TIME_DOMAIN_DEVICE_EXT;
    infos[1].timeDomain = VK_TIME_DOMAIN_QUERY_PERFORMANCE_COUNTER_EXT;
    uint64_t values[2] = {};
    if (functions.GetCalibratedTimestampsEXT(device, 2, infos, values, &r_max_deviation) != VK_SUCCESS) return false;
    r_gpu_ticks = values[0];
    r_cpu_ticks = (int64_t)values[1];
    return true;
}

uint32_t DeviceDriverVulkan::timestamp_valid_bits(uint32_t p_queue_family_index)
{
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &count, nullptr);
    if (p_queue_family_index >= count) return 0;

    std::vector<VkQueueFamilyProperties> props(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &count, props.data());
    return props[p_queue_family_index].timestampValidBits;
}

DeviceDriverVulkan::QueryPool DeviceDriverVulkan::query_pool_create_timestamp(uint32_t p_query_count)
{
    VkQueryPoolCreateInfo query_pool_ci{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    query_pool_ci.queryType = VK_QUERY_TYPE_TIMESTAMP;
    query_pool_ci.queryCount = p_query_count;
    query_pool_ci.pipelineStatistics = 0;

    QueryPool query_pool;
    query_pool.capacity = p_query_count;
    VkResult err = vkCreateQueryPool(device, &query_pool_ci, nullptr, &query_pool.pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan timestamp query pool.");

    return query_pool;
}

DeviceDriverVulkan::QueryPool DeviceDriverVulkan::query_pool_create_occlusion(uint32_t p_query_count)
{
    VkQueryPoolCreateInfo query_pool_ci{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    query_pool_ci.queryType = VK_QUERY_TYPE_OCCLUSION;
    query_pool_ci.queryCount = p_query_count;

    QueryPool query_pool;
    query_pool.capacity = p_query_count;
    VkResult err = vkCreateQueryPool(device, &query_pool_ci, nullptr, &query_pool.pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan occlusion query pool.");
    return query_pool;
}

DeviceDriverVulkan::QueryPool DeviceDriverVulkan::query_pool_create_pipeline_statistics(uint32_t p_query_count, VkQueryPipelineStatisticFlags p_stats)
{
    VkQueryPoolCreateInfo query_pool_ci{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    query_pool_ci.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
    query_pool_ci.queryCount = p_query_count;
    query_pool_ci.pipelineStatistics = p_stats;

    QueryPool query_pool;
    query_pool.capacity = p_query_count;
    VkResult err = vkCreateQueryPool(device, &query_pool_ci, nullptr, &query_pool.pool);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan pipeline-statistics query query_pool.");
    return query_pool;
}

void DeviceDriverVulkan::query_pool_free(QueryPool& r_query_pool)
{
    if (r_query_pool.pool) {
        vkDestroyQueryPool(device, r_query_pool.pool, nullptr);
        r_query_pool.pool = VK_NULL_HANDLE;
    }
}

Error DeviceDriverVulkan::query_pool_get_results(const QueryPool& p_query_pool, uint32_t p_first, uint32_t p_count, uint64_t* r_results, uint32_t p_stride_u64)
{
    using enum Error;
    if (p_count == 0) return OK;
    const VkDeviceSize stride = (VkDeviceSize)p_stride_u64 * sizeof(uint64_t);
    VkResult err = vkGetQueryPoolResults(device, p_query_pool.pool, p_first, p_count, (size_t)p_count * stride, r_results, stride, VK_QUERY_RESULT_64_BIT);
    if (err == VK_NOT_READY) return FAILED;
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan query pool results.");
    return OK;
}

void DeviceDriverVulkan::command_reset_query_pool(VkCommandBuffer p_cmd, const QueryPool& p_query_pool, uint32_t p_first, uint32_t p_count)
{
    vkCmdResetQueryPool(p_cmd, p_query_pool.pool, p_first, p_count);
}

void DeviceDriverVulkan::command_write_timestamp(VkCommandBuffer p_cmd, const QueryPool& p_query_pool, VkPipelineStageFlags2 p_stage, uint32_t p_index)
{
    vkCmdWriteTimestamp2(p_cmd, p_stage, p_query_pool.pool, p_index);
}

void DeviceDriverVulkan::command_begin_query(VkCommandBuffer p_cmd, const QueryPool& p_query_pool, uint32_t p_index, VkQueryControlFlags p_flags)
{
    vkCmdBeginQuery(p_cmd, p_query_pool.pool, p_index, p_flags);
}

void DeviceDriverVulkan::command_end_query(VkCommandBuffer p_cmd, const QueryPool& p_query_pool, uint32_t p_index)
{
    vkCmdEndQuery(p_cmd, p_query_pool.pool, p_index);
}

}
