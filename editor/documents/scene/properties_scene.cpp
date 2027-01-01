#include <editor/documents/scene/properties_panel.h>
#include <editor/application/editor_context.h>
#include <editor/ui/ui_widgets.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/import/terrain_cooker.h>
#include <core/project/project.h>
#include <drivers/sdl/dialogs_sdl.h>
#include <IconsFontAwesome6.h>
#include <filesystem>
#include <core/scene/scene.h>
#include <imgui.h>
#include <cfloat>
#include <cstdio>
#include <core/scene/component_serialize.h>
#include <editor/documents/scene/inspector_archive.h>
#include <editor/documents/scene/property_section.h>
#include <editor/assets/import/asset_import_tracker.h>

namespace hh {

void PropertiesPanel::_draw_scene(EditorContext& ctx, Scene& world)
{
    InspectorArchive inspector(ctx);
    serialize(inspector, world.environment);
    serialize(inspector, world.physics);
    _draw_terrain(ctx, world);
}

void PropertiesPanel::_draw_terrain(EditorContext& ctx, Scene& world)
{
    if (property_section("Terrain")) {
        const AssetRegistry::Entry* entry = ctx.assets && world.guid.valid() ? ctx.assets->find(world.guid) : nullptr;
        std::error_code ec;
        const bool has_base = entry && ctx.project && std::filesystem::exists(ctx.project->source_path(world.guid), ec);
        const bool busy = entry && ctx.imports && ctx.imports->importing(entry->path);
        ui_property("Ground");
        ImGui::Checkbox("##terrain_enabled", &world.terrain.enabled);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Terrain in this scene. Land you haven't shaped is flat.");
        ImGui::BeginDisabled(!world.terrain.enabled);
        ui_property("Ground Height");
        ImGui::DragFloat("##terrain_ground_height", &world.terrain.ground_height, 0.1f, -2000.0f, 2000.0f, "%.1f m");
        const bool ground_edited = ImGui::IsItemDeactivatedAfterEdit();
        ui_property("Heightmap");
        ImGui::BeginDisabled(!entry || busy);
        if (ImGui::Button(ICON_FA_FILE_IMPORT "  Import...", ImVec2(-FLT_MIN, 0.0f))) {
            const std::filesystem::path file = drivers::SDLDialogs::open_file({ { "Heightmaps", "png;tga;bmp;jpg;jpeg" }, { "All Files", "*" } });
            if (!file.empty()) TerrainCooker::import_heightmap(ctx, world.guid, entry->path, file, world.terrain);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(entry ? "Optional. Places a grayscale image at the world center, 1 m per pixel. Use 16-bit for smooth terrain." : "Save the scene first.");
        if (has_base) {
            ImGui::BeginDisabled(busy);
            ui_property("Black Height");
            ImGui::DragFloat("##terrain_height_min", &world.terrain.height_min, 1.0f, -2000.0f, world.terrain.height_max, "%.1f m");
            bool rebuild = ground_edited || ImGui::IsItemDeactivatedAfterEdit();
            ui_property("White Height");
            ImGui::DragFloat("##terrain_height_max", &world.terrain.height_max, 1.0f, world.terrain.height_min, 6000.0f, "%.1f m");
            rebuild = rebuild || ImGui::IsItemDeactivatedAfterEdit();
            ui_property("Tiles");
            rebuild = ImGui::Button(ICON_FA_ARROWS_ROTATE "  Rebuild", ImVec2(-FLT_MIN, 0.0f)) || rebuild;
            ImGui::EndDisabled();
            if (rebuild && !busy) TerrainCooker::generate(ctx, world.guid, entry->path, world.terrain);
        }
        ImGui::EndDisabled();
    }
}

}
