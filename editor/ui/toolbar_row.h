#pragma once
#include <imgui.h>
#include <cstddef>

namespace hh {

struct EditorContext;
struct EditorDocument;

struct ToolbarRow
{
    ImVec2 min;
    ImVec2 max;
    float x = 0.0f;

    float _row_y() const;

    void begin();
    void begin(ImVec2 p_min, ImVec2 p_max);
    void end();
    bool icon(const char* p_id, const char* p_icon, const char* p_tooltip = nullptr, bool p_active = false, bool p_enabled = true);
    bool search(const char* p_id, char* r_buf, size_t p_size, float p_width = 0.0f);
    void backdrop(float p_width);
    void align_right(float p_width);
    void align_center(float p_width);
    float icon_width() const;
    float remaining() const;
    bool button(const char* p_label, const char* p_tooltip = nullptr, bool p_active = false, bool p_enabled = true);
    bool tab(const char* p_icon, const char* p_name, bool p_active);
    bool menu(const char* p_label, bool p_enabled = true);
    void end_menu();
    bool dropdown(const char* p_id, const char* p_preview, float p_width = 0.0f);
    void end_dropdown();
    bool save(EditorContext& ctx, EditorDocument& r_window);
    void gap();
    void separator();
    void item(float p_width);
    void text(const char* p_text);
    ImVec2 inner_max() const;
};

}
