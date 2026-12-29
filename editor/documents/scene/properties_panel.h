#pragma once
#include <editor/assets/resource_viewer_panel.h>
#include <editor/layout/panel.h>
#include <core/scene/scene.h>
#include <IconsFontAwesome6.h>
#include <vector>

namespace hh {

enum class PropertiesTab : uint8_t { ASSET, SELECTION, BODY, FACE, SKIN, EYES, HAIR, MATERIAL, TEXTURE };

struct PropertiesPanel : Panel
{
    PropertiesTab tabs[(size_t)ViewerKind::COUNT] = { PropertiesTab::SELECTION };
    ViewerKind kind = ViewerKind::NONE;
    uint64_t _seen_selection = UINT64_MAX;

    Entity rotation_entity = ENTITY_NULL;
    quat rotation_seen = quat(1.0f, 0.0f, 0.0f, 0.0f);
    vec3 rotation_euler = vec3(0.0f);

    const char* name() const override { return "Properties"; }
    const char* icon() const override { return ICON_FA_TABLE_LIST; }
    ImVec2 window_padding() const override { return ImVec2(0.0f, 0.0f); }
    ImGuiWindowFlags window_flags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }

    static const std::vector<PropertiesTab>& tabs_for(ViewerKind p_kind);
    static bool has_tab(ViewerKind p_kind, PropertiesTab p_tab);
    static bool _stays(PropertiesTab p_tab) { return p_tab == PropertiesTab::MATERIAL || p_tab == PropertiesTab::TEXTURE; }
    void _sync_tab(EditorContext& ctx);
    void _draw_tabs(EditorContext& ctx, PanelTabs* r_side, ToolbarRow* r_row);
    void _draw_asset(EditorContext& ctx);
    void _draw_world(EditorContext& ctx, bool p_scene);
    void _draw_scene(EditorContext& ctx, Scene& world);
    void _draw_entity(EditorContext& ctx, Scene& world, Entity selected);
    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
