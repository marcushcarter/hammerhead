#include <editor/layout/panel.h>
#include <core/base/cpu_profiler.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_widgets.h>
#include <imgui_internal.h>

namespace hh {

static ImGuiID g_header_press = 0;

PanelHeaderResult panel_header(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max, bool p_draggable, bool p_alone)
{
    const UiStyle& ui = ui_style();
    PanelHeaderResult result;
    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ui.color.header, ui.dock.rounding, p_alone ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop);

    ImGui::SetCursorScreenPos(p_min);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##grab", ImVec2(ImMax(1.0f, p_max.x - p_min.x), ImMax(1.0f, p_max.y - p_min.y)));
    result.context = ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
    const bool bare = ImGui::IsItemHovered();
    const ImGuiID id = ImGui::GetItemID();
    const bool inside = ImGui::IsMouseHoveringRect(p_min, p_max) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    const ImGuiID active = ImGui::GetActiveID();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && inside && !popup && (active == 0 || active == id)) g_header_press = id;
    if ((popup || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) && g_header_press == id) g_header_press = 0;
    if (p_draggable && (bare || g_header_press == id)) ui_grab_cursor();
    if (p_draggable && g_header_press == id && ImGui::IsMouseDragging(ImGuiMouseButton_Left, ui.dock.drag_threshold)) {
        result.dragged = true;
        g_header_press = 0;
        ImGui::ClearActiveID();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", r_panel.name());

    float tools_x = p_min.x;
    if (const char* icon = r_panel.icon()) {
        const float side = p_max.y - p_min.y;
        ui_text_centered(ImGui::GetWindowDrawList(), p_min, ImVec2(p_min.x + side, p_max.y), ui.color.text_dim, icon);
        tools_x = p_min.x + side - ui.dock.header_pad;
    }
    ToolbarRow row;
    row.begin(ImVec2(tools_x, p_min.y), p_max);
    ImGui::PushID("##header");
    r_panel.draw_header(ctx, row);
    ImGui::PopID();
    row.end();
    return result;
}

void panel_body(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    const ImVec2 size(ImMax(1.0f, p_max.x - p_min.x), ImMax(1.0f, p_max.y - p_min.y));
    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ui.color.panel, ui.dock.rounding, ImDrawFlags_RoundCornersBottom);
    ImGui::SetCursorScreenPos(p_min);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui.color.transparent);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, r_panel.window_padding());
    ImGui::PushID(r_panel.name());
    const bool visible = ImGui::BeginChild("##content", size, ImGuiChildFlags_AlwaysUseWindowPadding, r_panel.window_flags());
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (visible) {
        const CpuScope scope(cpu_profiler().intern(r_panel.name()));
        r_panel.draw_contents(ctx);
        ui_category_flush();
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
    ImGui::PopID();
}

void panel_draw(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    const float gap = ImFloor(ui.dock.gap * 0.5f);
    const ImVec2 a(p_min.x + gap, p_min.y + gap);
    const ImVec2 b(p_max.x - gap, p_max.y - gap);
    ImGui::PushID(r_panel.name());
    panel_frame(ctx, r_panel, a, b, false);
    ImGui::PopID();
}

void panel_frame(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max, bool p_draggable, PanelHeaderResult* r_result)
{
    const UiStyle& ui = ui_style();
    if (p_max.x - p_min.x < 1.0f || p_max.y - p_min.y < 1.0f) return;
    const float header_y = ImMin(p_min.y + ui.dock.header_height, p_max.y);
    const bool body = p_max.y - header_y >= ui.row;
    const PanelHeaderResult res = panel_header(ctx, r_panel, p_min, ImVec2(p_max.x, header_y), p_draggable, !body);
    if (r_result) *r_result = res;
    if (body) panel_body(ctx, r_panel, ImVec2(p_min.x, header_y), p_max);
}

}
