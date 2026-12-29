#pragma once
#include <core/base/command_args.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace hh {

struct CpuProfiler
{
    static constexpr uint32_t MAX_LANES = 64;
    static constexpr uint32_t MAX_DEPTH = 32;
    static constexpr uint32_t FRAME_HISTORY = 16;
    static constexpr uint8_t FLAG_WAIT = 1;

    struct Zone {
        const char* name;
        int64_t begin;
        int64_t end;
        uint16_t lane;
        uint8_t depth;
        uint8_t flags;
        const char* category;
        CommandArgs args;
    };

    struct Lane {
        char name[32];
        uint16_t index;
        std::mutex mutex;
        std::vector<Zone> pending;

        const char* stack_name[MAX_DEPTH];
        int64_t stack_begin[MAX_DEPTH];
        uint8_t stack_flags[MAX_DEPTH];
        const char* stack_category[MAX_DEPTH];
        CommandArgs stack_args[MAX_DEPTH];
        uint32_t depth;
    };

    struct Frame {
        uint64_t number;
        int64_t begin;
        int64_t end;
    };

    struct FiberZones {
        const char* name[MAX_DEPTH];
        uint8_t flags[MAX_DEPTH];
        const char* category[MAX_DEPTH];
        uint32_t depth;
    };

    double ticks_to_ms = 0.0;
    double ticks_per_ns = 0.0;
    std::atomic<bool> enabled{ true };

    Lane* lanes[MAX_LANES] = {};
    std::atomic<uint32_t> lane_count{ 0 };
    std::mutex lane_mutex;
    uint16_t main_lane = 0;

    std::vector<Zone> zones;
    Frame frames[FRAME_HISTORY] = {};
    uint32_t frame_head = 0;
    uint64_t frame_total = 0;

    std::unordered_set<std::string> names;
    std::mutex names_mutex;

    void initialize();
    void shutdown();

    Lane* _lane();
    void main_lane_adopt();
    void main_lane_release();
    void begin_frame(uint64_t p_number);
    const char* intern(const std::string& p_name);
    void zone_begin(const char* p_name, uint8_t p_flags = 0, const char* p_category = nullptr, const CommandArgs& p_args = {});
    void zone_end();
    void set_thread_name(const char* p_name);
    void fiber_suspend(FiberZones& r_zones);
    void fiber_resume(const FiberZones& p_zones);

    const Frame* frame(uint64_t p_number) const;
    const Frame* last_complete_frame() const;
    const char* lane_name(uint32_t p_lane) const;
    static int64_t now();
};

CpuProfiler& cpu_profiler();

struct CpuScope
{
    CpuScope(const char* p_name, uint8_t p_flags = 0, const char* p_category = nullptr, const CommandArgs& p_args = {}) { cpu_profiler().zone_begin(p_name, p_flags, p_category, p_args); }
    ~CpuScope() { cpu_profiler().zone_end(); }
    CpuScope(const CpuScope&) = delete;
    CpuScope& operator=(const CpuScope&) = delete;
};

}
