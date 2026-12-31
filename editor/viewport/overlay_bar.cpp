#include <editor/viewport/overlay_bar.h>
#include <editor/ui/ui_widgets.h>
#include <editor/ui/ui_style.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <cstdio>
#include <algorithm>

namespace hh {

static void _overlay_push_style()
{
    const UiStyle& ui = ui_style();
    ImGui::PushStyleColor(ImGuiCol_Button, ui.color.menu_field);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui.color.menu_field_hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ui.color.accent);
    ImGui::PushStyleColor(ImGuiCol_Text, ui.color.text);
    ImGui::PushStyleColor(ImGuiCol_Border, ui.color.outline);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui.overlay.rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, ui.stroke.hairline);
}

static void _overlay_pop_style()
{
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(5);
}

void OverlayBar::begin(ImVec2 p_origin, ImVec2 p_region, Align p_align, float p_margin, float p_spacing)
{
    const UiStyle& ui = ui_style();
    origin = p_origin;
    region = p_region;
    align = p_align;
    margin = p_margin >= 0.0f ? p_margin : ui.overlay.margin;
    spacing = p_spacing >= 0.0f ? p_spacing : ui.overlay.spacing;
    row_y = origin.y + margin;
    cursor_x = (align == Align::LEFT) ? origin.x + margin : origin.x + region.x - margin;

    active_col = ui.color.accent;
}

void OverlayBar::end()
{

}

float OverlayBar::_place(float p_w)
{
    float x;
    if (align == Align::LEFT) {
        x = cursor_x;
        cursor_x += p_w + spacing;
    } else {
        cursor_x -= p_w;
        x = cursor_x;
        cursor_x -= spacing;
    }
    return x;
}

bool OverlayBar::_emit(const char* p_label, ImVec2 p_size, bool p_active)
{
    const ImVec2 fp = ImGui::GetStyle().FramePadding;
    float w = p_size.x, h = p_size.y;
    if (h <= 0.0f) h = ImGui::GetFrameHeight();
    if (w <= 0.0f) w = ImMax(h, ImGui::CalcTextSize(p_label, nullptr, true).x + fp.x * 2.0f);

    ImGui::SetCursorScreenPos(ImVec2(_place(w), row_y));

    _overlay_push_style();
    int pushed = 0;
    if (p_active) {
        ImGui::PushStyleColor(ImGuiCol_Button, active_col);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui_style().color.accent_hover);
        ImGui::PushStyleColor(ImGuiCol_Text, ui_style().color.text_hi);
        pushed = 3;
    }
    const bool clicked = ImGui::Button(p_label, ImVec2(w, h));
    if (pushed) ImGui::PopStyleColor(pushed);
    _overlay_pop_style();
    return clicked;
}

bool OverlayBar::button(const char* p_label, ImVec2 p_size)
{
    return _emit(p_label, p_size, false);
}

bool OverlayBar::toggle(const char* p_label, bool& p_active, ImVec2 p_size)
{
    const bool clicked = _emit(p_label, p_size, p_active);
    if (clicked) p_active = !p_active;
    return clicked;
}

void OverlayBar::gap(float p_w)
{
    if (p_w < 0.0f) p_w = ui_style().overlay.group_gap;
    if (align == Align::LEFT) cursor_x += p_w;
    else cursor_x -= p_w;
}

}
