#include <editor/viewport/tool_strip.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <imgui_internal.h>

namespace hh {

void ToolStrip::begin(ImVec2 p_origin)
{
    const UiStyle::ToolStrip& s = ui_style().tool_strip;
    origin = ImVec2(p_origin.x + s.margin, p_origin.y + s.margin);
    y = origin.y + s.pad;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    _splitter.Split(dl, 2);
    _splitter.SetCurrentChannel(dl, 1);
}

bool ToolStrip::button(const char* p_id, const char* p_icon, const char* p_tooltip, bool p_active, bool p_enabled)
{
    const UiStyle& ui = ui_style();
    const float size = ui.tool_strip.button;
    const ImVec2 a(origin.x + ui.tool_strip.pad, y);
    const ImVec2 b(a.x + size, a.y + size);
    y = b.y + ui.tool_strip.gap;

    ImGui::SetCursorScreenPos(a);
    const bool pressed = ImGui::InvisibleButton(p_id, ImVec2(size, size));
    const bool hovered = p_enabled && ImGui::IsItemHovered();
    if (p_tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", p_tooltip);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = ui.radius.md;
    if (p_active) dl->AddRectFilled(a, b, ui.color.selection, r);
    else if (hovered) dl->AddRectFilled(a, b, ui.color.overlay_hover, r);
    ImU32 col = p_active ? ui.color.text_hi : ui.color.text;
    if (!p_enabled) col = ui_with_alpha(col, ui.alpha.disabled);
    ui_text_centered(dl, a, b, col, p_icon);
    return pressed && p_enabled;
}

void ToolStrip::separator()
{
    const UiStyle& ui = ui_style();
    const float inset = ui.tool_strip.pad + ui.space.xs;
    const float w = ui.tool_strip.button + ui.tool_strip.pad * 2.0f;
    y += ui.space.xxs;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(origin.x + inset, ImFloor(y) + 0.5f), ImVec2(origin.x + w - inset, ImFloor(y) + 0.5f), ui.color.line);
    y += ui.space.xxs + 1.0f;
}

void ToolStrip::end()
{
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    _splitter.SetCurrentChannel(dl, 0);
    const ImVec2 b(origin.x + ui.tool_strip.button + ui.tool_strip.pad * 2.0f, y - ui.tool_strip.gap + ui.tool_strip.pad);
    dl->AddRectFilled(origin, b, ui.color.overlay, ui.tool_strip.rounding);
    _splitter.Merge(dl);
}

}
