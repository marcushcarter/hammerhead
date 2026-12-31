#include <drivers/vulkan/submission_thread.h>
#include <core/debug/cpu_profiler.h>
#include <core/base/error.h>
#include <windows.h>

namespace hh::drivers {

void SubmissionThread::initialize(VkDevice p_device, VkQueue p_graphics_queue, VkQueue p_present_queue)
{
    device = p_device;
    graphics_queue = p_graphics_queue;
    present_queue = p_present_queue;
    pushed = completed = 0;
    quit = false;
    failure.store(VK_SUCCESS);
    swapchain_stale.store(false);
    thread = std::thread(&SubmissionThread::_run, this);
}

void SubmissionThread::shutdown()
{
    if (!thread.joinable()) return;
    {
        std::lock_guard lock(mutex);
        quit = true;
    }
    work_cv.notify_one();
    thread.join();
}

uint64_t SubmissionThread::push(const Job& p_job)
{
    uint64_t ticket;
    {
        std::lock_guard lock(mutex);
        jobs.push_back(p_job);
        ticket = ++pushed;
    }
    work_cv.notify_one();
    return ticket;
}

void SubmissionThread::wait(uint64_t p_ticket)
{
    std::unique_lock lock(mutex);
    done_cv.wait(lock, [&] { return completed >= p_ticket; });
}

void SubmissionThread::drain()
{
    std::unique_lock lock(mutex);
    const uint64_t ticket = pushed;
    done_cv.wait(lock, [&] { return completed >= ticket; });
}

void SubmissionThread::_run()
{
    SetThreadDescription(GetCurrentThread(), L"Submission");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    cpu_profiler().set_thread_name("Submission");

    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex);
            work_cv.wait(lock, [&] { return quit || !jobs.empty(); });
            if (jobs.empty()) return;
            job = jobs.front();
            jobs.pop_front();
        }
        _execute(job);
        {
            std::lock_guard lock(mutex);
            completed++;
        }
        done_cv.notify_all();
    }
}

void SubmissionThread::_execute(const Job& p_job)
{
    VkResult result = failure.load(std::memory_order_relaxed);
    if (result == VK_SUCCESS || p_job.kind == JobKind::WAIT_IDLE) {
        CpuProfiler& cpu = cpu_profiler();
        std::unique_lock queue_lock(queue_mutex, std::defer_lock);
        if (p_job.kind != JobKind::ACQUIRE) queue_lock.lock();
        switch (p_job.kind) {
            case JobKind::SUBMIT:
                cpu.zone_begin("Queue Submit");
                result = _submit(p_job);
                break;
            case JobKind::UPLOAD:
                cpu.zone_begin("Upload Submit");
                result = _submit(p_job);
                break;
            case JobKind::PRESENT:
                cpu.zone_begin("Queue Present");
                result = _present(p_job);
                break;
            case JobKind::ACQUIRE:
                cpu.zone_begin("Swapchain Acquire", CpuProfiler::FLAG_WAIT);
                result = _acquire(p_job);
                break;
            case JobKind::WAIT_IDLE:
                cpu.zone_begin("Wait Idle", CpuProfiler::FLAG_WAIT);
                result = vkDeviceWaitIdle(device);
                break;
        }
        cpu.zone_end();

        if (result != VK_SUCCESS && p_job.kind != JobKind::UPLOAD) {
            static const char* NAMES[] = { "submit", "upload", "present", "acquire", "wait idle" };
            log_write("Submission: %s returned %d", NAMES[(uint32_t)p_job.kind], (int)result);
            failure.store(result, std::memory_order_release);
        }
    }
    if (p_job.r_result) *p_job.r_result = result;
}

VkResult SubmissionThread::_submit(const Job& p_job)
{
    VkCommandBufferSubmitInfo cmd{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
    cmd.commandBuffer = p_job.cmd;
    VkSemaphoreSubmitInfo wait_info{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
    wait_info.semaphore = p_job.wait_semaphore;
    wait_info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSemaphoreSubmitInfo signal_info{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
    signal_info.semaphore = p_job.signal_semaphore;
    signal_info.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

    VkSubmitInfo2 submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
    submit.waitSemaphoreInfoCount = p_job.wait_semaphore ? 1u : 0u;
    submit.pWaitSemaphoreInfos = &wait_info;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &cmd;
    submit.signalSemaphoreInfoCount = p_job.signal_semaphore ? 1u : 0u;
    submit.pSignalSemaphoreInfos = &signal_info;

    if (p_job.r_submit_ticks) *p_job.r_submit_ticks = CpuProfiler::now();
    return vkQueueSubmit2(graphics_queue, 1, &submit, p_job.fence);
}

VkResult SubmissionThread::_present(const Job& p_job)
{
    VkPresentInfoKHR present{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &p_job.wait_semaphore;
    present.swapchainCount = 1;
    present.pSwapchains = &p_job.swapchain;
    present.pImageIndices = &p_job.image_index;

    const VkResult result = vkQueuePresentKHR(present_queue, &present);
    if (result != VK_ERROR_OUT_OF_DATE_KHR && result != VK_SUBOPTIMAL_KHR) return result;
    swapchain_stale.store(true, std::memory_order_release);
    return VK_SUCCESS;
}

VkResult SubmissionThread::_acquire(const Job& p_job)
{
    uint32_t index = UINT32_MAX;
    const VkResult result = vkAcquireNextImageKHR(device, p_job.swapchain, UINT64_MAX, p_job.signal_semaphore, VK_NULL_HANDLE, &index);
    const bool acquired = result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
    *p_job.r_image_index = acquired ? index : UINT32_MAX;
    if (result != VK_ERROR_OUT_OF_DATE_KHR && result != VK_SUBOPTIMAL_KHR) return result;
    swapchain_stale.store(true, std::memory_order_release);
    return VK_SUCCESS;
}

}
