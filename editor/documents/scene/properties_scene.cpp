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
        ui_property("Spacing");
        ImGui::DragFloat("##terrain_spacing", &world.terrain.spacing, 0.01f, 0.01f, 100.0f, "%.2f m");
        ui_property("Height Min");
        ImGui::DragFloat("##terrain_height_min", &world.terrain.height_min, 1.0f, -10000.0f, world.terrain.height_max, "%.1f m");
        ui_property("Height Max");
        ImGui::DragFloat("##terrain_height_max", &world.terrain.height_max, 1.0f, world.terrain.height_min, 10000.0f, "%.1f m");
        ImGui::BeginDisabled(has_base);
        ui_property("Size");
        static constexpr uint32_t SIZES[] = { 257, 513, 1025, 2049, 4097, 8193, 16385 };
        char size_label[32];
        std::snprintf(size_label, sizeof(size_label), "%u x %u", world.terrain.size, world.terrain.size);
        if (ImGui::BeginCombo("##terrain_size", size_label)) {
            for (uint32_t s : SIZES) {
                char label[32];
                std::snprintf(label, sizeof(label), "%u x %u", s, s);
                if (ImGui::Selectable(label, s == world.terrain.size)) world.terrain.size = s;
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(has_base ? "The imported heightmap sets the size." : "Samples per side of the flat terrain. Width is (size - 1) x spacing.");
        ui_property("Base Height");
        ImGui::DragFloat("##terrain_base_height", &world.terrain.base_height, 1.0f, world.terrain.height_min, world.terrain.height_max, "%.1f m");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(has_base ? "The imported heightmap sets the heights." : "Height of the flat terrain.");
        ImGui::EndDisabled();
        ui_property("Heightmap");
        ImGui::BeginDisabled(!entry || busy);
        if (ImGui::Button(ICON_FA_FILE_IMPORT "  Import...", ImVec2(-FLT_MIN, 0.0f))) {
            const std::filesystem::path file = drivers::SDLDialogs::open_file({ { "Heightmaps", "png;tga;bmp;jpg;jpeg" }, { "All Files", "*" } });
            if (!file.empty()) TerrainCooker::import_heightmap(ctx, world.guid, entry->path, file, world.terrain);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(entry ? "Replaces the base layer with a grayscale image. Use 16-bit for smooth terrain." : "Save the scene first.");
        ui_property("Maps");
        ImGui::BeginDisabled(!entry || busy);
        if (ImGui::Button(ICON_FA_ARROWS_ROTATE "  Generate", ImVec2(-FLT_MIN, 0.0f))) TerrainCooker::generate(ctx, world.guid, entry->path, world.terrain);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(!entry ? "Save the scene first." : has_base ? "Rebuilds the runtime terrain from the imported heightmap and the current settings." : "Builds a flat terrain from the size and base height.");
    }
}

}
