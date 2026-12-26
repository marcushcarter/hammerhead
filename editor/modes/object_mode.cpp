#include <editor/modes/object_mode.h>
#include <editor/documents/scene/scene_document.h>
#include <editor/play/editor_play.h>
#include <editor/ui/ui_widgets.h>
#include <editor/viewport/tool_strip.h>
#include <editor/viewport/viewport.h>
#include <imgui.h>
#include <iterator>

namespace hh {

static bool _simulating(const EditorContext& ctx)
{
    return ctx.play && ctx.play->active() && ctx.play->playing() && ctx.play->simulating;
}

void ObjectMode::draw_properties(EditorContext& ctx, PropertiesPanel& r_panel)
{
    r_panel._draw_world(ctx, false);
}

void ObjectMode::draw_tools(EditorContext& ctx, ToolStrip& r_strip)
{
    ViewportView& view = viewport_view();
    if (_simulating(ctx)) {
        struct SimButton { SimTool tool; const char* id; const char* icon; const char* tip; };
        static constexpr SimButton SIM[] = {
            { SimTool::SELECT, "##sim_select", ICON_FA_ARROW_POINTER, "Select" },
            { SimTool::SPAWN, "##sim_spawn", ICON_FA_SHAPES, "Spawn shapes (right-click to pick the shape)" },
            { SimTool::GRAB, "##sim_grab", ICON_FA_HAND, "Grab physics bodies" },
        };
        static_assert(std::size(SIM) == (size_t)SimTool::COUNT);
        for (const SimButton& b : SIM) {
            if (r_strip.button(b.id, b.icon, b.tip, view.sim_tool == b.tool)) view.sim_tool = b.tool;
            if (b.tool != SimTool::SPAWN) continue;
            ui_menu_push_style();
            if (ImGui::BeginPopupContextItem("##spawn_shape")) {
                for (int i = 0; i < (int)SpawnShape::COUNT; i++) {
                    if (!ImGui::MenuItem(spawn_shape_name((SpawnShape)i), nullptr, (int)view.spawn_shape == i)) continue;
                    view.spawn_shape = (SpawnShape)i;
                    view.sim_tool = SimTool::SPAWN;
                }
                ImGui::EndPopup();
            }
            ui_menu_pop_style();
        }
        return;
    }

    struct ToolButton { ViewAction action; const char* id; const char* icon; const char* tip; };
    static constexpr ToolButton TOOLS[] = {
        { ViewAction::SELECT, "##tool_select", ICON_FA_ARROW_POINTER, "Select" },
        { ViewAction::MOVE, "##tool_move", ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT, "Move" },
        { ViewAction::ROTATE, "##tool_rotate", ICON_FA_ROTATE, "Rotate" },
        { ViewAction::SCALE, "##tool_scale", ICON_FA_UP_RIGHT_AND_DOWN_LEFT_FROM_CENTER, "Scale" },
        { ViewAction::ALL, "##tool_all", ICON_FA_CROSSHAIRS, "Move, rotate and scale" },
    };
    static_assert(std::size(TOOLS) == (size_t)ViewAction::COUNT);
    for (const ToolButton& t : TOOLS) {
        if (r_strip.button(t.id, t.icon, t.tip, view.action == t.action)) view.action = t.action;
    }
    if (!ctx.scene_document) return;
    r_strip.separator();
    bool& world = ctx.scene_document->viewport.gizmo_world;
    if (r_strip.button("##orientation", world ? ICON_FA_GLOBE : ICON_FA_LOCATION_CROSSHAIRS, world ? "Global orientation" : "Local orientation", false)) world = !world;
}

}
