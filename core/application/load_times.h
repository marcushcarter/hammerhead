#pragma once
#include <chrono>
#include <string_view>
#include <vector>

namespace hh {

struct LoadTimes
{
    using Clock = std::chrono::steady_clock;

    struct Step {
        std::string_view name;
        float seconds = 0.0f;
    };

    std::vector<Step> steps;
    std::string_view current;
    Clock::time_point begun;
    Clock::time_point last;
    bool finished = false;

    void step(std::string_view p_name);
    void finish();
};

}
