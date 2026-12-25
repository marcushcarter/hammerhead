#pragma once
#include <editor/layout/panel.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct Workspace;
struct EditorDocument;
struct ViewportView;

struct ViewportPanel : Panel
{
    Workspace& workspace;

    explicit ViewportPanel(Workspace& r_workspace) : workspace(r_workspace) {}

    const char* name() const override { return "Viewport"; }
    const char* icon() const override { return ICON_FA_DISPLAY; }
    ImVec2 window_padding() const override { return ImVec2(0.0f, 0.0f); }
    ImGuiWindowFlags window_flags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }

    void _draw_mode(ToolbarRow& r_row);
    void _draw_shading(ToolbarRow& r_row, ViewportView& r_view);
    void _draw_overlays(ToolbarRow& r_row, ViewportView& r_view, uint32_t p_overlays);
    void _draw_play(EditorContext& ctx, ToolbarRow& r_row);
    void _draw_camera(EditorContext& ctx, ToolbarRow& r_row);
    void _draw_document(EditorContext& ctx, EditorDocument& r_document, ImVec2 p_min, ImVec2 p_max);

    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
