#include <core/threading/thread.h>
#include <cstdio>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#ifdef __APPLE__
#include <pthread/qos.h>
#else
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#endif

namespace hh {

#ifdef _WIN32

uint32_t thread_processor_count()
{
    const uint32_t active = (uint32_t)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return active ? active : 1;
}

void thread_set_name(const char* p_name)
{
    using SetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
    static const SetThreadDescriptionFn fn = (SetThreadDescriptionFn)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription");
    if (!fn) return;
    wchar_t wide[32];
    std::swprintf(wide, 32, L"%hs", p_name);
    fn(GetCurrentThread(), wide);
}

void thread_set_background_priority()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
}

void thread_set_high_priority()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
}

void thread_pin(uint32_t p_processor)
{
    if (p_processor >= 64) return;
    SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << p_processor);
}

void thread_unpin()
{
    DWORD_PTR process = 0;
    DWORD_PTR system = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && process) SetThreadAffinityMask(GetCurrentThread(), process);
}

#else

uint32_t thread_processor_count()
{
    const uint32_t count = std::thread::hardware_concurrency();
    return count ? count : 1;
}

void thread_set_name(const char* p_name)
{
#ifdef __APPLE__
    pthread_setname_np(p_name);
#else
    char name[16];
    std::snprintf(name, sizeof(name), "%.15s", p_name);
    pthread_setname_np(pthread_self(), name);
#endif
}

void thread_set_background_priority()
{
#ifdef __APPLE__
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#else
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 5);
#endif
}

void thread_set_high_priority()
{
#ifdef __APPLE__
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#else
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -5);
#endif
}

void thread_pin(uint32_t p_processor)
{
    (void)p_processor;
}

void thread_unpin()
{
}

#endif

}
