#include <core/application/load_times.h>
#include <core/base/error.h>
#include <algorithm>
#include <cstdio>
#include <string>

namespace hh {

void LoadTimes::step(std::string_view p_name)
{
    if (finished) return;
    const Clock::time_point now = Clock::now();
    if (current.empty()) begun = now;
    else {
        auto it = std::find_if(steps.begin(), steps.end(), [this](const Step& p_step) { return p_step.name == current; });
        if (it == steps.end()) it = steps.insert(steps.end(), { current, 0.0f });
        it->seconds += std::chrono::duration<float>(now - last).count();
    }
    current = p_name;
    last = now;
}

void LoadTimes::finish()
{
    if (finished) return;
    step("Done");
    finished = true;
    std::string text;
    for (const Step& s : steps) {
        char part[96];
        std::snprintf(part, sizeof(part), "%s%.*s %.2f", text.empty() ? "" : ", ", (int)s.name.size(), s.name.data(), s.seconds);
        text += part;
    }
    log_write("Loaded in %.2f s: %s", std::chrono::duration<float>(last - begun).count(), text.c_str());
}

}
