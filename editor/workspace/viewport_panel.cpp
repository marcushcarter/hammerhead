#include <editor/workspace/viewport_panel.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <core/rendering/render_path/editor_render_path.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <core/rendering/features/editor/debug_view_menu.h>
#include <editor/documents/editor_document.h>
#include <editor/modes/editor_mode.h>
#include <editor/play/editor_play.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_widgets.h>
#include <editor/viewport/tool_strip.h>
#include <editor/viewport/viewport.h>
#include <editor/workspace/workspace.h>
#include <imgui_internal.h>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace hh {

static int _debug_view(const char* p_name)
{
    for (int i = 0; i < DEBUG_VIEW_COUNT; i++) {
        if (std::strcmp(DEBUG_VIEWS[i].name, p_name) == 0) return i;
    }
    return 0;
}

void ViewportPanel::_draw_mode(ToolbarRow& r_row)
{
    if (workspace.modes.empty()) return;
    char label[64];
    const EditorMode& current = workspace.active_mode();
    std::snprintf(label, sizeof(label), "%s  %s", current.icon(), current.name());
    if (r_row.dropdown("##edit_mode", label)) {
        for (uint32_t i = 0; i < (uint32_t)workspace.modes.size(); i++) {
            const EditorMode& m = *workspace.modes[i];
            std::snprintf(label, sizeof(label), "%s  %s", m.icon(), m.name());
            if (!ImGui::Selectable(label, i == workspace.mode)) continue;
            workspace.mode = i;
            workspace.scene.properties.tabs[0] = PropertiesTab::PROPERTIES;
        }
        r_row.end_dropdown();
    }
    r_row.gap();
}

void ViewportPanel::_draw_shading(ToolbarRow& r_row, ViewportView& r_view)
{
    ViewportView& view = r_view;
    static const int LIT = 0;
    static const int SOLID = _debug_view("Dev");
    static const int UNLIT = _debug_view("Base Color");
    struct Preset { const char* id; const char* icon; const char* tip; bool wireframe; int view; };
    const Preset presets[] = {
        { "##shade_wire", ICON_FA_DRAW_POLYGON, "Wireframe", true, LIT },
        { "##shade_unlit", ICON_FA_CIRCLE_HALF_STROKE, "Unlit (base color)", false, UNLIT },
        { "##shade_solid", ICON_FA_CIRCLE, "Solid (sun only, no shadows)", false, SOLID },
        { "##shade_lit", ICON_FA_SUN, "Lit", false, LIT },
    };
    const float dv_w = ImFloor(ImGui::GetFontSize() * 8.0f);
    r_row.backdrop((r_row.icon_width() + ui_style().header.item_gap) * 4.0f + dv_w);
    for (const Preset& p : presets) {
        const bool on = view.wireframe == p.wireframe && view.debug_view == p.view;
        if (r_row.icon(p.id, p.icon, p.tip, on)) {
            view.wireframe = p.wireframe;
            view.debug_view = p.view;
        }
    }
    view.debug_view = ImClamp(view.debug_view, 0, DEBUG_VIEW_COUNT - 1);
    if (r_row.dropdown("##debug_view", DEBUG_VIEWS[view.debug_view].name, dv_w)) {
        debug_view_menu_items(view.debug_view);
        r_row.end_dropdown();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Debug view");
}

void ViewportPanel::_draw_overlays(ToolbarRow& r_row, ViewportView& r_view, uint32_t p_overlays)
{
    ViewportView& view = r_view;
    if (r_row.dropdown("##overlays", ICON_FA_LAYER_GROUP)) {
        for (int i = 0; i < (int)ViewOverlay::COUNT; i++) {
            const ViewOverlay overlay = (ViewOverlay)i;
            if (!(p_overlays & (1u << i))) continue;
            ImGui::Checkbox(view_overlay_name(overlay), &view.overlay(overlay));
        }
        ImGui::Separator();
        ImGui::Checkbox("Freeze Culling", &view.culling_paused);
        ImGui::Checkbox("Frame Stats", &view.stats);
        r_row.end_dropdown();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Overlays");
}

void ViewportPanel::_draw_play(EditorContext& ctx, ToolbarRow& r_row)
{
    const UiStyle& ui = ui_style();
    const bool playing = ctx.pie_is_playing && ctx.pie_is_playing();
    const bool paused = playing && ctx.pie_is_paused && ctx.pie_is_paused();
    const bool scaled = playing && ctx.pie_is_scaled && ctx.pie_is_scaled();
    const bool can_play = workspace.scene.can_play() && ctx.pie_toggle_play;
    const bool can_run = ctx.project && ctx.project->loaded() && ctx.run_toggle && ctx.run_is_running;
    const bool running = can_run && ctx.run_is_running(ctx.project->root);

    const float step = r_row.icon_width() + ui.header.item_gap;
    const float speed_w = ImFloor(ImGui::GetFontSize() * 3.0f);
    const float group_w = step * 5.0f + speed_w;
    r_row.align_center(group_w + ui.header.item_gap);
    r_row.backdrop(group_w);

    if (r_row.icon("##play", playing ? ICON_FA_STOP : ICON_FA_PLAY, playing ? "Stop" : (can_play ? "Play (F8 possesses the player)" : "Open a scene to play"), playing, can_play || playing)) ctx.pie_toggle_play();
    if (r_row.icon("##pause", paused ? ICON_FA_PLAY : ICON_FA_PAUSE, paused ? "Resume" : "Pause and edit", paused, playing && (bool)ctx.pie_toggle_pause)) ctx.pie_toggle_pause();
    if (r_row.icon("##step", ICON_FA_FORWARD_STEP, "Step one frame", false, paused && (bool)ctx.pie_step)) ctx.pie_step();
    if (r_row.icon("##scaled", ICON_FA_FORWARD, scaled ? "Back to normal speed" : "Run at the set speed", scaled, playing && (bool)ctx.pie_toggle_scaled)) ctx.pie_toggle_scaled();
    if (ctx.play) {
        r_row.item(speed_w);
        if (ImGui::InputFloat("##play_speed", &ctx.play->speed, 0.0f, 0.0f, "%gx")) ctx.play->speed = ImClamp(ctx.play->speed, EditorPlay::MIN_SPEED, EditorPlay::MAX_SPEED);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Play speed (time scale)");
    }
    if (r_row.icon("##run_game", running ? ICON_FA_SQUARE : ICON_FA_GAMEPAD, running ? "Stop the game" : "Run the full game in its own window", running, can_run)) ctx.run_toggle(ctx.project->root);
}

void ViewportPanel::_draw_camera(EditorContext& ctx, ToolbarRow& r_row)
{
    if (!ctx.editor_camera) return;
    const float w = ImFloor(ImGui::GetFontSize() * 4.0f);
    r_row.align_right(w);
    r_row.item(w);
    ImGui::DragFloat("##camera_speed", &ctx.editor_camera->speed, 0.01f, OrbitCamera::MIN_SPEED, OrbitCamera::MAX_SPEED, ICON_FA_VIDEO " %.2fx", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Camera speed (WASD, Q, E)");
}

void ViewportPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    if (workspace.viewing_asset && !workspace.active_document) {
        ResourceViewerPanel& viewer = workspace.resource_viewer;
        if (ViewportView* view = viewer.view()) {
            _draw_shading(r_row, *view);
            _draw_overlays(r_row, *view, 1u << (viewer.particle() ? (uint32_t)ViewOverlay::PARTICLES : (uint32_t)ViewOverlay::BONES));
        }
        viewer.draw_tools(ctx, r_row);
        return;
    }
    const bool scene_view = !workspace.active_document;
    if (scene_view) _draw_mode(r_row);
    _draw_shading(r_row, viewport_view());
    _draw_overlays(r_row, viewport_view(), ~(1u << (uint32_t)ViewOverlay::PARTICLES));
    if (scene_view) _draw_play(ctx, r_row);
    _draw_camera(ctx, r_row);
}

void ViewportPanel::_draw_document(EditorContext& ctx, EditorDocument& r_document, ImVec2 p_min, ImVec2 p_max)
{
    ImGui::SetCursorScreenPos(p_min);
    ImGui::PushID(&r_document);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool visible = ImGui::BeginChild("##document_view", ImVec2(p_max.x - p_min.x, p_max.y - p_min.y), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    if (visible && r_document._created) {
        const bool lock = r_document.locked(ctx);
        if (lock) ImGui::BeginDisabled();
        r_document.on_update(ctx, ImGui::GetIO().DeltaTime);
        if (lock) ImGui::EndDisabled();
        if (viewport_view().stats && r_document.preview_scene()) Viewport::draw_stats(ctx, p_min, ctx.renderer->main_view, ctx.render_path ? &ctx.render_path->visibility : nullptr);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
    ImGui::PopID();
}

void ViewportPanel::draw_contents(EditorContext& ctx)
{
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x < 2.0f || avail.y < 2.0f) return;
    const ImVec2 max(min.x + avail.x, min.y + avail.y);
    if (EditorDocument* d = workspace.active_document) {
        _draw_document(ctx, *d, min, max);
        return;
    }
    if (workspace.viewing_asset) {
        ImGui::PushID("##asset_view");
        workspace.resource_viewer.draw_contents(ctx);
        ImGui::PopID();
        return;
    }
    SceneDocument& scene = workspace.scene;
    scene.draw_view(ctx, min, max);
    if (workspace.modes.empty() || (!scene.has_world() && !scene.active_template())) return;
    ToolStrip strip;
    strip.begin(min);
    workspace.active_mode().draw_tools(ctx, strip);
    strip.end();
}

}
