#pragma once
#include <imgui.h>

namespace hh {

struct ToolStrip
{
    ImVec2 origin = ImVec2(0.0f, 0.0f);
    float y = 0.0f;
    ImDrawListSplitter _splitter;

    void begin(ImVec2 p_origin);
    bool button(const char* p_id, const char* p_icon, const char* p_tooltip, bool p_active, bool p_enabled = true);
    void separator();
    void end();
};

}
