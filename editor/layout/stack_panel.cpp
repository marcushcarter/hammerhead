#include <editor/layout/stack_panel.h>
#include <core/base/cpu_profiler.h>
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

void StackPanel::_draw_tabs(ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ui.color.header, ui.dock.rounding, ImDrawFlags_RoundCornersBottomLeft);
    const Panel* shown = _current();
    const float size = p_max.x - p_min.x - ui.space.xxs * 2.0f;
    float y = p_min.y + ui.space.xxs;
    for (View& v : views) {
        if (!v.open) continue;
        ImGui::PushID(v.panel);
        const char* icon = v.panel->icon() ? v.panel->icon() : ICON_FA_SQUARE;
        if (ui_side_tab(ImVec2(p_min.x + ui.space.xxs, y), size, icon, v.panel->name(), v.panel == shown)) current = v.panel;
        if (v.closable && ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) close(v.panel);
        ImGui::PopID();
        y += size + ui.space.xxs;
    }
}

void StackPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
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
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float strip = ui_style().dock.header_height;
    _draw_tabs(origin, ImVec2(origin.x + strip, origin.y + avail.y));
    Panel* p = _current();
    if (!p) return;
    ImGui::SetCursorScreenPos(ImVec2(origin.x + strip, origin.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, p->window_padding());
    ImGui::PushID(p->name());
    const bool visible = ImGui::BeginChild("##view", ImVec2(ImMax(1.0f, avail.x - strip), avail.y), ImGuiChildFlags_AlwaysUseWindowPadding, p->window_flags());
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
