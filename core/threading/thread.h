#pragma once
#include <cstdint>
#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#elif defined(_MSC_VER)
#include <intrin.h>
#endif

#ifdef _MSC_VER
#define NO_INLINE __declspec(noinline)
#else
#define NO_INLINE __attribute__((noinline))
#endif

namespace hh {

#ifdef _WIN32
static constexpr bool THREAD_PINNING = true;
#else
static constexpr bool THREAD_PINNING = false;
#endif

inline void cpu_pause()
{
#if defined(_M_X64) || defined(__x86_64__)
    _mm_pause();
#elif defined(_MSC_VER)
    __yield();
#else
    __asm__ volatile("yield");
#endif
}

uint32_t thread_processor_count();
void thread_set_name(const char* p_name);
void thread_set_background_priority();
void thread_set_high_priority();
void thread_pin(uint32_t p_processor);
void thread_unpin();

}
