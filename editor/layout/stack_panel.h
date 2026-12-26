#pragma once
#include <editor/layout/panel.h>
#include <vector>

namespace hh {

struct StackPanel : Panel
{
    struct View {
        Panel* panel = nullptr;
        bool closable = false;
        bool open = true;
    };

    const char* _name = "";
    const char* _icon = nullptr;
    std::vector<View> views;
    Panel* current = nullptr;

    StackPanel(const char* p_name, const char* p_icon) : _name(p_name), _icon(p_icon) {}

    void add(Panel* p_panel, bool p_closable, bool p_open = true);
    void open(Panel* p_panel);
    void close(Panel* p_panel);
    bool is_open(const Panel* p_panel) const;
    void reset();
    View* _find(const Panel* p_panel);
    Panel* _current();

    const char* name() const override { return _name; }
    const char* icon() const override { return _icon; }
    ImVec2 window_padding() const override { return ImVec2(0.0f, 0.0f); }
    ImGuiWindowFlags window_flags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }
    void _draw_tabs(PanelTabs* r_side, ToolbarRow* r_row);
    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
