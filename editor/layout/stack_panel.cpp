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

void StackPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    const UiStyle& ui = ui_style();
    Panel* shown = _current();
    float width = 0.0f;
    for (const View& v : views) {
        if (v.open) width += ImGui::CalcTextSize(v.panel->name()).x + ui.header.menu_pad_x * 2.0f + ui.header.item_gap;
    }
    if (width > 0.0f) r_row.backdrop(width - ui.header.item_gap);
    for (View& v : views) {
        if (!v.open) continue;
        ImGui::PushID(v.panel);
        if (r_row.button(v.panel->name(), nullptr, v.panel == shown)) current = v.panel;
        if (v.closable && ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) close(v.panel);
        ImGui::PopID();
    }
    if (shown && _find(shown)->closable) {
        if (r_row.icon("##close_view", ICON_FA_XMARK, "Close")) close(shown);
    }
    r_row.gap();
    if (Panel* p = _current()) {
        ImGui::PushID(p);
        p->draw_header(ctx, r_row);
        ImGui::PopID();
    }
}

void StackPanel::draw_contents(EditorContext& ctx)
{
    Panel* p = _current();
    if (!p) return;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, p->window_padding());
    ImGui::PushID(p->name());
    const bool visible = ImGui::BeginChild("##view", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding, p->window_flags());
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
