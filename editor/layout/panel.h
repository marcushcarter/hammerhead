#pragma once
#include <editor/application/editor_context.h>
#include <editor/ui/ui_style.h>
#include <imgui.h>
#include <cstdint>

namespace hh {

struct ToolbarRow;

enum class PanelSlot { SIDE, BOTTOM };
enum class TabEdge : uint8_t { LEFT, RIGHT, TOP };

struct Panel
{
    TabEdge tab_edge = TabEdge::LEFT;
    uint32_t tab_count = 0;

    virtual ~Panel() = default;
    virtual const char* name() const = 0;
    virtual const char* title() const { return name(); }
    virtual const char* icon() const { return nullptr; }
    virtual bool closable() const { return false; }
    virtual PanelSlot slot() const { return PanelSlot::SIDE; }
    virtual void draw_header(EditorContext& ctx, ToolbarRow& r_row) { (void)ctx; (void)r_row; }
    virtual void draw_contents(EditorContext& ctx) = 0;
    virtual ImGuiWindowFlags window_flags() const { return 0; }
    virtual ImVec2 window_padding() const { return ui_style().panel.padding; }
    virtual void shutdown() {}
};

struct PanelTabs
{
    ImVec2 at = ImVec2(0.0f, 0.0f);
    float size = 0.0f;
    ImVec2 body_min = ImVec2(0.0f, 0.0f);
    ImVec2 body_size = ImVec2(1.0f, 1.0f);

    static float height(uint32_t p_count);
    bool body_visible() const { return body_size.x >= ui_style().row; }
    void begin(TabEdge p_edge);
    bool tab(const char* p_icon, const char* p_name, bool p_active);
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
