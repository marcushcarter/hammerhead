#pragma once
#include <editor/layout/panel.h>
#include <core/scene/scene.h>
#include <IconsFontAwesome6.h>

namespace hh {

enum class PropertiesTab : uint8_t { PROPERTIES, SCENE, GAME, MATERIAL, TEXTURE };

struct PropertiesPanel : Panel
{
    PropertiesTab tabs[2] = { PropertiesTab::PROPERTIES, PropertiesTab::PROPERTIES };
    bool in_asset = false;
    uint64_t _seen_selection = UINT64_MAX;

    Entity rotation_entity = ENTITY_NULL;
    quat rotation_seen = quat(1.0f, 0.0f, 0.0f, 0.0f);
    vec3 rotation_euler = vec3(0.0f);

    const char* name() const override { return "Properties"; }
    const char* icon() const override { return ICON_FA_TABLE_LIST; }
    ImVec2 window_padding() const override { return ImVec2(0.0f, 0.0f); }
    ImGuiWindowFlags window_flags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }

    static bool _stays(PropertiesTab p_tab) { return p_tab == PropertiesTab::MATERIAL || p_tab == PropertiesTab::TEXTURE; }
    void _sync_tab(EditorContext& ctx);
    void _draw_tabs(EditorContext& ctx, PanelTabs* r_side, ToolbarRow* r_row);
    void _draw_asset(EditorContext& ctx);
    void _draw_game(EditorContext& ctx);
    void _draw_world(EditorContext& ctx, bool p_scene);
    void _draw_scene(EditorContext& ctx, Scene& world);
    void _draw_entity(EditorContext& ctx, Scene& world, Entity selected);
    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
