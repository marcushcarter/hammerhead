#include <core/threading/fiber.h>
#include <core/base/error.h>
#include <cstdint>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace hh {

#ifdef _WIN32

static void WINAPI _fiber_start(void* p_param)
{
    Fiber* fiber = static_cast<Fiber*>(p_param);
    fiber->entry(fiber->data);
    std::abort();
}

bool Fiber::create(void (*p_entry)(void* p_data), void* p_data, size_t p_stack_commit, size_t p_stack_reserve)
{
    entry = p_entry;
    data = p_data;
    handle = CreateFiberEx(p_stack_commit, p_stack_reserve, FIBER_FLAG_FLOAT_SWITCH, &_fiber_start, this);
    if (!handle) log_write("Fiber: CreateFiberEx failed (%lu).", GetLastError());
    return handle != nullptr;
}

void Fiber::destroy()
{
    if (handle) DeleteFiber(handle);
    *this = {};
}

bool Fiber::thread_to_fiber()
{
    handle = ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    converted = handle != nullptr;
    if (converted) return true;
    const DWORD error = GetLastError();
    if (error == ERROR_ALREADY_FIBER) handle = GetCurrentFiber();
    else log_write("Fiber: ConvertThreadToFiberEx failed (%lu).", error);
    return handle != nullptr;
}

void Fiber::fiber_to_thread()
{
    if (converted) ConvertFiberToThread();
    *this = {};
}

void Fiber::switch_to(Fiber& r_from, Fiber& r_to)
{
    (void)r_from;
    SwitchToFiber(r_to.handle);
}

#else

extern "C" void hh_fiber_switch(void** r_from, void* p_to) __asm__("hh_fiber_switch");
extern "C" void hh_fiber_start() __asm__("hh_fiber_start");

#if defined(__x86_64__)

static constexpr size_t FRAME_WORDS = 8;

__asm__(R"(
.text
.p2align 4
.globl hh_fiber_switch
hh_fiber_switch:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $8, %rsp
    stmxcsr (%rsp)
    fnstcw 4(%rsp)
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    ldmxcsr (%rsp)
    fldcw 4(%rsp)
    addq $8, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret

.p2align 4
.globl hh_fiber_start
hh_fiber_start:
    .cfi_startproc
    .cfi_undefined rip
    movq %r12, %rdi
    callq *%r13
    ud2
    .cfi_endproc
)");

static void _frame_setup(uint64_t* r_frame, void (*p_entry)(void* p_data), void* p_data)
{
    r_frame[0] = 0x0000037F00001F80ull;
    r_frame[3] = (uint64_t)p_entry;
    r_frame[4] = (uint64_t)p_data;
    r_frame[7] = (uint64_t)&hh_fiber_start;
}

#elif defined(__aarch64__)

static constexpr size_t FRAME_WORDS = 22;

__asm__(R"(
.text
.p2align 4
.globl hh_fiber_switch
hh_fiber_switch:
    sub sp, sp, #176
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mrs x9, fpcr
    str x9, [sp, #160]
    mov x9, sp
    str x9, [x0]
    mov sp, x1
    ldr x9, [sp, #160]
    msr fpcr, x9
    ldp x19, x20, [sp, #0]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    ldp d8, d9, [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    add sp, sp, #176
    ret

.p2align 4
.globl hh_fiber_start
hh_fiber_start:
    .cfi_startproc
    .cfi_undefined x30
    mov x0, x19
    blr x20
    brk #1
    .cfi_endproc
)");

static void _frame_setup(uint64_t* r_frame, void (*p_entry)(void* p_data), void* p_data)
{
    r_frame[0] = (uint64_t)p_data;
    r_frame[1] = (uint64_t)p_entry;
    r_frame[11] = (uint64_t)&hh_fiber_start;
}

#else
#error "Fiber: unsupported processor."
#endif

bool Fiber::create(void (*p_entry)(void* p_data), void* p_data, size_t p_stack_commit, size_t p_stack_reserve)
{
    (void)p_stack_commit;
    entry = p_entry;
    data = p_data;
    const size_t page = (size_t)sysconf(_SC_PAGESIZE);
    stack_size = (p_stack_reserve + page - 1) / page * page + page;
    stack = mmap(nullptr, stack_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (stack == MAP_FAILED) {
        log_write("Fiber: mmap failed (%d).", errno);
        *this = {};
        return false;
    }
    if (mprotect(stack, page, PROT_NONE) != 0) {
        log_write("Fiber: mprotect failed (%d).", errno);
        destroy();
        return false;
    }
    uint64_t* frame = (uint64_t*)((char*)stack + stack_size) - FRAME_WORDS;
    _frame_setup(frame, p_entry, p_data);
    handle = frame;
    return true;
}

void Fiber::destroy()
{
    if (stack) munmap(stack, stack_size);
    *this = {};
}

bool Fiber::thread_to_fiber()
{
    *this = {};
    converted = true;
    return true;
}

void Fiber::fiber_to_thread()
{
    *this = {};
}

void Fiber::switch_to(Fiber& r_from, Fiber& r_to)
{
    hh_fiber_switch(&r_from.handle, r_to.handle);
}

#endif

}
