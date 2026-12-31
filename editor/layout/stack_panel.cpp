#include <editor/layout/stack_panel.h>
#include <core/debug/cpu_profiler.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_widgets.h>
#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

namespace hh {

void StackPanel::add(Panel* p_panel, bool p_closable, bool p_open)
{
    views.push_back({ p_panel, p_closable, p_open });
}

StackPanel::View* StackPanel::_find(const Panel* p_panel)
{
    for (View& v : views) if (v.panel == p_panel) return &v;
    return nullptr;
}

void StackPanel::open(Panel* p_panel)
{
    if (View* v = _find(p_panel)) {
        v->open = true;
        current = p_panel;
    }
}

void StackPanel::close(Panel* p_panel)
{
    View* v = _find(p_panel);
    if (!v || !v->closable) return;
    v->open = false;
    if (current == p_panel) current = nullptr;
}

bool StackPanel::is_open(const Panel* p_panel) const
{
    for (const View& v : views) if (v.panel == p_panel) return v.open;
    return false;
}

void StackPanel::reset()
{
    for (View& v : views) v.open = !v.closable;
    current = nullptr;
}

Panel* StackPanel::_current()
{
    if (current && is_open(current)) return current;
    current = nullptr;
    for (View& v : views) {
        if (!v.open) continue;
        current = v.panel;
        break;
    }
    return current;
}

void StackPanel::_draw_tabs(PanelTabs* r_side, ToolbarRow* r_row)
{
    const Panel* shown = _current();
    tab_count = 0;
    for (View& v : views) {
        if (!v.open) continue;
        tab_count++;
        ImGui::PushID(v.panel);
        const char* icon = v.panel->icon() ? v.panel->icon() : ICON_FA_SQUARE;
        if (r_side ? r_side->tab(icon, v.panel->title(), v.panel == shown) : r_row->tab(icon, v.panel->title(), v.panel == shown)) current = v.panel;
        if (v.closable && ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) close(v.panel);
        ImGui::PopID();
    }
}

void StackPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    if (tab_edge == TabEdge::TOP) {
        _draw_tabs(nullptr, &r_row);
        r_row.gap();
    }
    Panel* shown = _current();
    if (shown && _find(shown)->closable) {
        if (r_row.icon("##close_view", ICON_FA_XMARK, "Close")) close(shown);
    }
    if (Panel* p = _current()) {
        ImGui::PushID(p);
        p->draw_header(ctx, r_row);
        ImGui::PopID();
    }
}

void StackPanel::draw_contents(EditorContext& ctx)
{
    PanelTabs tabs;
    tabs.begin(tab_edge);
    if (tab_edge != TabEdge::TOP) _draw_tabs(&tabs, nullptr);
    Panel* p = _current();
    if (!p || !tabs.body_visible()) return;
    ImGui::SetCursorScreenPos(tabs.body_min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, p->window_padding());
    ImGui::PushID(p->name());
    const bool visible = ImGui::BeginChild("##view", tabs.body_size, ImGuiChildFlags_AlwaysUseWindowPadding, p->window_flags());
    ImGui::PopStyleVar();
    if (visible) {
        const CpuScope scope(cpu_profiler().intern(p->name()));
        p->draw_contents(ctx);
        ui_category_flush();
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
    ImGui::PopID();
}

}
