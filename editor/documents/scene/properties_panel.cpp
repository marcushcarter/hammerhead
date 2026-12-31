#include <editor/documents/scene/properties_panel.h>
#include <editor/application/editor_context.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <editor/assets/browser/content_browser_panel.h>
#include <editor/assets/browser/resource_viewer_panel.h>
#include <editor/assets/browser/textures_tab.h>
#include <editor/documents/material/material_editor.h>
#include <editor/documents/scene/editor_selection.h>
#include <editor/documents/scene/scene_document.h>
#include <editor/modes/editor_mode.h>
#include <IconsFontAwesome6.h>
#include <filesystem>
#include <core/scene/template.h>
#include <core/scene/scene.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <string>
#include <vector>
#include <editor/documents/scene/property_section.h>

namespace hh {

void PropertiesPanel::_draw_asset(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    ImGui::PushID((int)tabs[(size_t)kind]);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ui.panel.padding);
    const bool shown = ImGui::BeginChild("##asset_properties", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (shown) {
        ResourceViewerPanel& viewer = *ctx.resource_viewer;
        viewer.draw_properties(ctx, tabs[(size_t)kind]);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
    ImGui::PopID();
}

const std::vector<PropertiesTab>& PropertiesPanel::tabs_for(ViewerKind p_kind)
{
    static const std::vector<PropertiesTab> scene = { PropertiesTab::ASSET, PropertiesTab::SELECTION, PropertiesTab::MATERIAL, PropertiesTab::TEXTURE };
    static const std::vector<PropertiesTab> human = { PropertiesTab::ASSET, PropertiesTab::BODY, PropertiesTab::FACE, PropertiesTab::SKIN, PropertiesTab::EYES, PropertiesTab::HAIR };
    static const std::vector<PropertiesTab> asset = { PropertiesTab::ASSET, PropertiesTab::MATERIAL, PropertiesTab::TEXTURE };
    if (p_kind == ViewerKind::NONE) return scene;
    return p_kind == ViewerKind::HUMAN ? human : asset;
}

bool PropertiesPanel::has_tab(ViewerKind p_kind, PropertiesTab p_tab)
{
    const std::vector<PropertiesTab>& items = tabs_for(p_kind);
    return std::find(items.begin(), items.end(), p_tab) != items.end();
}

void PropertiesPanel::_sync_tab(EditorContext& ctx)
{
    if (!ctx.selection || ctx.selection->version == _seen_selection) return;
    _seen_selection = ctx.selection->version;
    if (ctx.selection->scene) tabs[0] = PropertiesTab::ASSET;
    else if (!ctx.selection->empty() && !_stays(tabs[0])) tabs[0] = PropertiesTab::SELECTION;
}

void PropertiesPanel::_draw_tabs(EditorContext& ctx, PanelTabs* r_side, ToolbarRow* r_row)
{
    const bool asset = kind != ViewerKind::NONE;
    const std::filesystem::path& path = ctx.resource_viewer->path;
    const std::string type = asset ? ContentBrowserPanel::type_name(path.extension().string()) : "Scene";
    PropertiesTab& current = tabs[(size_t)kind];
    const std::vector<PropertiesTab>& items = tabs_for(kind);
    tab_count = (uint32_t)items.size();
    for (const PropertiesTab t : items) {
        const char* icon = nullptr;
        const char* tip = nullptr;
        switch (t) {
            case PropertiesTab::ASSET: icon = asset ? ContentBrowserPanel::icon_for(path, false) : ICON_FA_EARTH_AMERICAS; tip = type.c_str(); break;
            case PropertiesTab::SELECTION: icon = ctx.mode ? ctx.mode->icon() : ICON_FA_CUBE; tip = "Selection"; break;
            case PropertiesTab::BODY: icon = ICON_FA_PERSON; tip = "Body"; break;
            case PropertiesTab::FACE: icon = ICON_FA_FACE_SMILE; tip = "Face"; break;
            case PropertiesTab::SKIN: icon = ICON_FA_DROPLET; tip = "Skin"; break;
            case PropertiesTab::EYES: icon = ICON_FA_EYE; tip = "Eyes"; break;
            case PropertiesTab::HAIR: icon = ICON_FA_SCISSORS; tip = "Hair"; break;
            case PropertiesTab::MATERIAL: icon = ICON_FA_PALETTE; tip = "Materials"; break;
            case PropertiesTab::TEXTURE: icon = ICON_FA_IMAGE; tip = "Textures"; break;
        }
        ImGui::PushID((int)t);
        if (r_side ? r_side->tab(icon, tip, current == t) : r_row->tab(icon, tip, current == t)) current = t;
        ImGui::PopID();
    }
}

void PropertiesPanel::_draw_world(EditorContext& ctx, bool p_scene)
{
    const UiStyle& ui = ui_style();
    if (!ctx.template_doc && ctx.scene_document && !ctx.scene_document->has_world()) return;
    if (!ctx.scene || !ctx.selection) return;
    Scene& world = *ctx.scene;


    const Entity selected = ctx.selection->primary();
    if (!p_scene && !world.valid(selected)) {
        ImGui::SetCursorPos(ImVec2(ui.space.lg, ui.space.lg));
        ImGui::TextDisabled("Nothing selected");
        return;
    }
    const float inset = ui_category_inset();
    ui_field_push_style();
    const UiStyle::Palette& pal = ui.pal;
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ui_hex_over(0x00000045, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ui_hex_over(0x0000002a, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ui_hex_over(0x00000060, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_Button, ui_hex_over(0x00000045, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui_hex_over(0x0000002a, pal.SECTION_BACK));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui.space.lg, ImFloor((ui.row - ui.space.sm - ImGui::GetFontSize()) * 0.5f)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui.radius.sm);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(inset, ui.space.md));
    const bool shown = ImGui::BeginChild("##properties_scroll", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    property_sections_begin();
    if (shown) {
        if (p_scene) _draw_scene(ctx, world);
        else _draw_entity(ctx, world, selected);
        property_section_end();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(5);
    ui_field_pop_style();
}

void PropertiesPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    if (tab_edge == TabEdge::TOP) _draw_tabs(ctx, nullptr, &r_row);
}

void PropertiesPanel::draw_contents(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    _sync_tab(ctx);
    PanelTabs side;
    side.begin(tab_edge);
    if (tab_edge != TabEdge::TOP) _draw_tabs(ctx, &side, nullptr);
    if (!side.body_visible()) return;
    ImGui::SetCursorScreenPos(side.body_min);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, ui.space.xxs));
    const bool shown = ImGui::BeginChild("##tab_body", side.body_size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (shown) {
        switch (tabs[(size_t)kind]) {
            case PropertiesTab::ASSET:
                if (kind != ViewerKind::NONE) _draw_asset(ctx);
                else _draw_world(ctx, true);
                break;
            case PropertiesTab::SELECTION: if (ctx.mode) ctx.mode->draw_properties(ctx, *this); break;
            case PropertiesTab::BODY:
            case PropertiesTab::FACE:
            case PropertiesTab::SKIN:
            case PropertiesTab::EYES:
            case PropertiesTab::HAIR: _draw_asset(ctx); break;
            case PropertiesTab::MATERIAL: if (ctx.material_editor) ctx.material_editor->draw(ctx); break;
            case PropertiesTab::TEXTURE: if (ctx.textures) ctx.textures->draw(ctx); break;
        }
    }
    ImGui::EndChild();
}

}
