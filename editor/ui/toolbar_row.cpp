#include <editor/ui/toolbar_row.h>
#include <editor/application/editor_context.h>
#include <editor/documents/editor_document.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

namespace hh {

static ImGuiID g_open_header_menu = 0;

void ToolbarRow::begin()
{
    const UiStyle& ui = ui_style();
    min = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    max = ImVec2(min.x + size.x, min.y + size.y);
    x = min.x + ui.header.pad_x;

    ImGui::PushClipRect(min, max, false);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(min, max, ui.color.toolbar);
    dl->AddLine(ImVec2(min.x, max.y - 1.0f), ImVec2(max.x, max.y - 1.0f), ui.color.line);
}

void ToolbarRow::begin(ImVec2 p_min, ImVec2 p_max)
{
    min = p_min;
    max = p_max;
    x = min.x + ui_style().dock.header_pad;
    ImGui::PushClipRect(min, max, true);
}

void ToolbarRow::end()
{
    ImGui::PopClipRect();
}

float ToolbarRow::icon_width() const
{
    return ImGui::GetFrameHeight();
}

float ToolbarRow::remaining() const
{
    return ImMax(0.0f, max.x - ui_style().dock.header_pad - x);
}

void ToolbarRow::backdrop(float p_width)
{
    const UiStyle& ui = ui_style();
    const float h = ImGui::GetFrameHeight();
    const float y = _row_y();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 1.0f, y - 1.0f), ImVec2(x + p_width + 1.0f, y + h + 1.0f), ui.color.group, ui.radius.md);
}

void ToolbarRow::align_right(float p_width)
{
    x = ImMax(x, max.x - ui_style().dock.header_pad - p_width);
}

void ToolbarRow::align_center(float p_width)
{
    x = ImMax(x, ImFloor((min.x + max.x - p_width) * 0.5f));
}

bool ToolbarRow::icon(const char* p_id, const char* p_icon, const char* p_tooltip, bool p_active, bool p_enabled)
{
    const UiStyle& ui = ui_style();
    const float h = ImGui::GetFrameHeight();
    const ImVec2 p(x, _row_y());
    const ImVec2 bmax(p.x + h, p.y + h);
    x += h + ui.header.item_gap;

    ImGui::SetCursorScreenPos(p);
    const bool pressed = ImGui::InvisibleButton(p_id, ImVec2(h, h));
    const bool hovered = p_enabled && ImGui::IsItemHovered();
    const bool held = p_enabled && ImGui::IsItemActive();
    if (p_tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", p_tooltip);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (p_active || held) dl->AddRectFilled(p, bmax, ui.color.selection, ui.radius.md);
    else if (hovered) dl->AddRectFilled(p, bmax, ui.color.header_hover, ui.radius.md);
    ImU32 col = (p_active || held) ? ui.color.text_hi : ui.color.text;
    if (!p_enabled) col = ui_with_alpha(ui.color.text, ui.alpha.disabled);
    ui_text_centered(dl, p, bmax, col, p_icon);
    return pressed && p_enabled;
}

bool ToolbarRow::search(const char* p_id, char* r_buf, size_t p_size, float p_width)
{
    const UiStyle& ui = ui_style();
    const float w = p_width > 0.0f ? p_width : remaining();
    if (w < ImGui::GetFrameHeight()) return false;
    const ImVec2 p(x, _row_y());
    x += w + ui.header.item_gap;
    ImGui::SetCursorScreenPos(p);
    ImGui::SetNextItemWidth(w);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ui.color.search);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ui.color.field_hover);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ui.color.search);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui.radius.md);
    const bool changed = ImGui::InputTextWithHint(p_id, ICON_FA_MAGNIFYING_GLASS "  Search", r_buf, p_size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    return changed;
}

ImVec2 ToolbarRow::inner_max() const
{
    return max;
}

float ToolbarRow::_row_y() const
{
    return ImFloor(min.y + (max.y - min.y - ImGui::GetFrameHeight()) * 0.5f);
}

bool ToolbarRow::button(const char* p_label, const char* p_tooltip, bool p_active, bool p_enabled)
{
    const UiStyle& ui = ui_style();
    const char* label_end = ImGui::FindRenderedTextEnd(p_label);
    const float h = ImGui::GetFrameHeight();
    const ImVec2 size(ImGui::CalcTextSize(p_label, label_end).x + ui.header.menu_pad_x * 2.0f, h);
    const ImVec2 p(x, _row_y());
    x += size.x + ui.header.item_gap;

    ImGui::SetCursorScreenPos(p);
    const bool pressed = ImGui::InvisibleButton(p_label, size);
    const bool hovered = p_enabled && ImGui::IsItemHovered();
    const bool held = p_enabled && ImGui::IsItemActive();
    if (p_tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", p_tooltip);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 bmax(p.x + size.x, p.y + size.y);
    if (p_active || held) dl->AddRectFilled(p, bmax, ui.color.accent);
    else if (hovered) dl->AddRectFilled(p, bmax, ui.color.header_hover);

    ImU32 col = (p_active || held) ? ui.color.text_hi : ui.color.pulldown_text;
    if (!p_enabled) col = ui_with_alpha(ui.color.pulldown_text, ui.alpha.disabled);
    ui_text_centered(dl, p, bmax, col, p_label, label_end);
    return pressed && p_enabled;
}

bool ToolbarRow::tab(const char* p_icon, const char* p_name, bool p_active)
{
    const UiStyle& ui = ui_style();
    const float h = ImGui::GetFrameHeight();
    const float text_w = ImGui::CalcTextSize(p_name).x;
    const ImVec2 p(x, _row_y());
    const ImVec2 bmax(p.x + h + text_w + ui.header.menu_pad_x, p.y + h);
    x = bmax.x + ui.header.item_gap;

    ImGui::SetCursorScreenPos(p);
    const bool pressed = ImGui::InvisibleButton("##tab", ImVec2(bmax.x - p.x, h));
    const bool hovered = ImGui::IsItemHovered();
    const bool on = p_active || pressed;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (on) dl->AddRectFilled(p, bmax, ui.color.selection, ui.radius.md);
    else if (hovered) dl->AddRectFilled(p, bmax, ui.color.header_hover, ui.radius.md);
    const ImU32 color = on ? ui.color.text_hi : ui.color.text_dim;
    ui_text_centered(dl, p, ImVec2(p.x + h, bmax.y), color, p_icon);
    dl->AddText(ImVec2(p.x + h, ImFloor(p.y + (h - ImGui::GetFontSize()) * 0.5f)), color, p_name);
    return pressed;
}

bool ToolbarRow::menu(const char* p_label, bool p_enabled)
{
    const UiStyle& ui = ui_style();
    const char* label_end = ImGui::FindRenderedTextEnd(p_label);
    const float h = ImGui::GetFrameHeight();
    const ImVec2 size(ImGui::CalcTextSize(p_label, label_end).x + ui.header.menu_pad_x * 2.0f, h);
    const ImVec2 p(x, _row_y());
    const ImVec2 bmax(p.x + size.x, p.y + size.y);
    x += size.x + ui.header.item_gap;

    ImGui::SetCursorScreenPos(p);
    const ImGuiID popup_id = ImGui::GetID(p_label);
    const bool open_now = ImGui::IsPopupOpen(popup_id, ImGuiPopupFlags_None);
    const bool pressed = ImGui::InvisibleButton(p_label, size, ImGuiButtonFlags_PressedOnClick);
    const bool hovered = p_enabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);

    if (p_enabled && pressed && !open_now) ImGui::OpenPopupEx(popup_id);
    else if (hovered && !open_now && g_open_header_menu != 0 && g_open_header_menu != popup_id && ImGui::IsPopupOpen(g_open_header_menu, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(popup_id);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (open_now) dl->AddRectFilled(p, bmax, ui.color.header_hover);
    else if (hovered) dl->AddRectFilled(p, bmax, ui.color.header_hover);
    const ImU32 col = p_enabled ? ui.color.pulldown_text : ui_with_alpha(ui.color.pulldown_text, ui.alpha.disabled);
    ui_text_centered(dl, p, bmax, col, p_label, label_end);

    const ImGuiViewport* vp = ImGui::GetWindowViewport();
    const float below = vp->WorkPos.y + vp->WorkSize.y - bmax.y;
    const float above = p.y - vp->WorkPos.y;
    if (below < above) ImGui::SetNextWindowPos(ImVec2(p.x, p.y - ui.menu.popup_offset), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    else ImGui::SetNextWindowPos(ImVec2(p.x, bmax.y + ui.menu.popup_offset), ImGuiCond_Always);
    ui_menu_push_style();
    const bool open = ImGui::BeginPopupEx(popup_id, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!open) {
        ui_menu_pop_style();
        return false;
    }
    g_open_header_menu = popup_id;
    return true;
}

void ToolbarRow::end_menu()
{
    ImGui::EndPopup();
    ui_menu_pop_style();
}

bool ToolbarRow::dropdown(const char* p_id, const char* p_preview, float p_width)
{
    const UiStyle& ui = ui_style();
    const float h = ImGui::GetFrameHeight();
    const float pad = ImGui::GetStyle().FramePadding.x;
    const float arrow = ui.header.dropdown_arrow;
    const char* preview_end = ImGui::FindRenderedTextEnd(p_preview);
    const float w = p_width > 0.0f ? p_width : ImGui::CalcTextSize(p_preview, preview_end).x + pad * 3.0f + arrow * 2.0f;
    const ImVec2 p(x, _row_y());
    const ImVec2 bmax(p.x + w, p.y + h);
    x += w + ui.header.item_gap;

    ImGui::SetCursorScreenPos(p);
    const ImGuiID popup_id = ImGui::GetID(p_id);
    const bool open_now = ImGui::IsPopupOpen(popup_id, ImGuiPopupFlags_None);
    const bool pressed = ImGui::InvisibleButton(p_id, ImVec2(w, h), ImGuiButtonFlags_PressedOnClick);
    const bool hovered = ImGui::IsItemHovered();
    if (pressed && !open_now) ImGui::OpenPopupEx(popup_id);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, bmax, open_now ? ui.color.selection : (hovered ? ui.color.menu_field_hover : ui.color.menu_field), ui.radius.md);
    const ImU32 text = open_now ? ui.color.text_hi : ui.color.text;
    const ImVec2 ts = ImGui::CalcTextSize(p_preview, preview_end);
    const ImVec2 tmin(p.x + pad, ImFloor(p.y + (h - ts.y) * 0.5f));
    const ImVec2 tmax(bmax.x - pad - arrow * 2.0f, bmax.y);
    ImGui::PushStyleColor(ImGuiCol_Text, text);
    ImGui::RenderTextEllipsis(dl, tmin, tmax, tmax.x, p_preview, preview_end, &ts);
    ImGui::PopStyleColor();
    ui_chevron(dl, ImVec2(ImFloor(bmax.x - pad - arrow * 0.5f) + 0.5f, ImFloor(p.y + h * 0.5f) + 0.5f), arrow * 2.0f, ImGuiDir_Down, ui_with_alpha(text, 0.8f), ui.stroke.thin);

    const ImGuiViewport* vp = ImGui::GetWindowViewport();
    const float below = vp->WorkPos.y + vp->WorkSize.y - bmax.y;
    const float above = p.y - vp->WorkPos.y;
    if (below < above) ImGui::SetNextWindowPos(ImVec2(p.x, p.y - ui.menu.popup_offset), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    else ImGui::SetNextWindowPos(ImVec2(p.x, bmax.y + ui.menu.popup_offset), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(FLT_MAX, FLT_MAX));
    ui_dropdown_push_style();
    const bool open = ImGui::BeginPopupEx(popup_id, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!open) ui_dropdown_pop_style();
    return open;
}

void ToolbarRow::end_dropdown()
{
    ImGui::EndPopup();
    ui_dropdown_pop_style();
}

bool ToolbarRow::save(EditorContext& ctx, EditorDocument& r_window)
{
    if (!button(ICON_FA_FLOPPY_DISK "  Save", "Save (Ctrl+S)", false, r_window.dirty())) return false;
    r_window.save(ctx);
    return true;
}

void ToolbarRow::gap()
{
    x += ui_style().header.group_gap;
}

void ToolbarRow::separator()
{
    const UiStyle& ui = ui_style();
    x += ui.header.item_gap * 2.0f;
    const float h = ImGui::GetFrameHeight();
    const float y = _row_y();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(ImFloor(x) + 0.5f, y + 2.0f), ImVec2(ImFloor(x) + 0.5f, y + h - 2.0f), ui.color.line);
    x += 1.0f + ui.header.item_gap * 3.0f;
}

void ToolbarRow::item(float p_width)
{
    ImGui::SetCursorScreenPos(ImVec2(x, _row_y()));
    ImGui::SetNextItemWidth(p_width);
    x += p_width + ui_style().header.item_gap;
}

void ToolbarRow::text(const char* p_text)
{
    const UiStyle& ui = ui_style();
    const ImVec2 size = ImGui::CalcTextSize(p_text);
    ImGui::GetWindowDrawList()->AddText(ImVec2(x, min.y + ImFloor((max.y - min.y - size.y) * 0.5f)), ui.color.text_dim, p_text);
    x += size.x + ui.header.item_gap;
}

}
