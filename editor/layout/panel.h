#pragma once
#include <editor/application/editor_context.h>
#include <editor/ui/ui_style.h>
#include <imgui.h>

namespace hh {

struct ToolbarRow;

enum class PanelSlot { SIDE, BOTTOM };

struct Panel
{
    virtual ~Panel() = default;
    virtual const char* name() const = 0;
    virtual const char* icon() const { return nullptr; }
    virtual bool closable() const { return false; }
    virtual PanelSlot slot() const { return PanelSlot::SIDE; }
    virtual void draw_header(EditorContext& ctx, ToolbarRow& r_row) { (void)ctx; (void)r_row; }
    virtual void draw_contents(EditorContext& ctx) = 0;
    virtual ImGuiWindowFlags window_flags() const { return 0; }
    virtual ImVec2 window_padding() const { return ui_style().panel.padding; }
    virtual void shutdown() {}
};

struct PanelHeaderResult
{
    bool dragged = false;
    bool context = false;
};

PanelHeaderResult panel_header(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max, bool p_draggable, bool p_alone = false);
void panel_frame(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max, bool p_draggable, PanelHeaderResult* r_result = nullptr);
void panel_body(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max);
void panel_draw(EditorContext& ctx, Panel& r_panel, ImVec2 p_min, ImVec2 p_max);

}
