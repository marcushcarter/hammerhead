#pragma once
#include <drivers/vulkan/vulkan.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>

namespace hh::drivers {

struct SubmissionThread
{
    enum class JobKind : uint8_t { SUBMIT, UPLOAD, PRESENT, ACQUIRE, WAIT_IDLE };

    struct Job {
        JobKind kind = JobKind::SUBMIT;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkSemaphore wait_semaphore = VK_NULL_HANDLE;
        VkSemaphore signal_semaphore = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain = VK_NULL_HANDLE;
        uint32_t image_index = UINT32_MAX;
        uint32_t* r_image_index = nullptr;
        VkResult* r_result = nullptr;
        int64_t* r_submit_ticks = nullptr;
    };

    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphics_queue = VK_NULL_HANDLE;
    VkQueue present_queue = VK_NULL_HANDLE;

    std::thread thread;
    std::mutex mutex;
    std::mutex queue_mutex;
    std::condition_variable work_cv;
    std::condition_variable done_cv;
    std::deque<Job> jobs;
    uint64_t pushed = 0;
    uint64_t completed = 0;
    bool quit = false;

    std::atomic<VkResult> failure{ VK_SUCCESS };
    std::atomic<bool> swapchain_stale{ false };

    ~SubmissionThread() { shutdown(); }

    void initialize(VkDevice p_device, VkQueue p_graphics_queue, VkQueue p_present_queue);
    void shutdown();
    uint64_t push(const Job& p_job);
    void wait(uint64_t p_ticket);
    void drain();
    bool failed() const { return failure.load(std::memory_order_acquire) != VK_SUCCESS; }

    void _run();
    void _execute(const Job& p_job);
    VkResult _submit(const Job& p_job);
    VkResult _present(const Job& p_job);
    VkResult _acquire(const Job& p_job);
};

}
