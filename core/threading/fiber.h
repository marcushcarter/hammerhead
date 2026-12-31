#pragma once
#include <cstddef>

namespace hh {

struct Fiber
{
    void* handle = nullptr;
    void* stack = nullptr;
    size_t stack_size = 0;
    void (*entry)(void* p_data) = nullptr;
    void* data = nullptr;
    bool converted = false;

    bool create(void (*p_entry)(void* p_data), void* p_data, size_t p_stack_commit, size_t p_stack_reserve);
    void destroy();
    bool thread_to_fiber();
    void fiber_to_thread();
    static void switch_to(Fiber& r_from, Fiber& r_to);
};

}
