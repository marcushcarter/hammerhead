#include <editor/documents/mesh/panels/mesh_details_panel.h>
#include <editor/documents/mesh/mesh_document.h>
#include <core/base/strings.h>
#include <editor/assets/asset_field.h>
#include <editor/assets/asset_registry.h>
#include <editor/ui/ui_widgets.h>
#include <editor/assets/import/import_dialog.h>
#include <editor/assets/import/mesh_cooker.h>
#include <editor/viewport/shape_gizmo.h>
#include <drivers/windows/dialogs_win32.h>
#include <editor/assets/import/asset_import_tracker.h>
#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cstdio>
#include <vector>

namespace hh {

static constexpr float SLOT_LABEL_SHARE = 0.4f;

void MeshDetailsPanel::_draw_warnings(EditorContext& ctx)
{
    (void)ctx;
    const RigPreview& rig = tab->rig_preview;
    if (rig.skinned && rig.missing_joints) ui_warning("%u of %u joints aren't in this skeleton", rig.missing_joints, (uint32_t)rig.rig.joints.size());
    if (tab->character && tab->idle.ready && !tab->idle.face.has_shapes) ui_warning("No face shapes in this mesh, so it can't blink. Reimport it to add them.");
    const uint32_t slots = tab->mesh_stats.slots;
    uint32_t empty = 0;
    for (uint32_t i = 0; i < slots; ++i) {
        if (i >= tab->materials.size() || !tab->materials[i].valid()) empty++;
    }
    if (empty) ui_warning("%u of %u material slots are empty", empty, slots);
    if (tab->materials.size() > slots && slots) ui_warning("Materials past slot %u aren't used by this mesh", slots - 1);
}

void MeshDetailsPanel::draw_contents(EditorContext& ctx)
{
    if (!tab) return;
    ui_field_push_style();

    if (ui_category("Info")) {
        const MeshStats& s = tab->mesh_stats;
        tab->draw_info();
        ImGui::Text("Vertices: %s", fmt_count(s.vertices));
        ImGui::Text("Triangles: %s", fmt_count(s.triangles));
        if (s.hair_triangles) {
            ImGui::Text("Hair Triangles: %s", fmt_count(s.hair_triangles));
        }
        ImGui::Text("Material Slots: %u", s.slots);
        if (s.joints) ImGui::Text("Joints: %u", s.joints);
        if (s.morphs) ImGui::Text("Face Shapes: %u", s.morphs);
        ImGui::Text("Meshlets: %s", fmt_count(s.meshlets));
        ImGui::Text("Meshlet Vertices: %s", fmt_count(s.meshlet_vertices));
        ImGui::Text("Meshlet Triangles: %s", fmt_count(s.meshlet_triangles));
        ImGui::Text("LODs: %u", s.lods);
        ImGui::Text("Size: %.2fm x %.2fm x %.2fm", s.size.x, s.size.y, s.size.z);
    }

    if (tab->mesh_stats.hair_triangles && ui_category("Preview")) {
        ImGui::BeginDisabled(!tab->character);
        ImGui::Checkbox("Hair Physics", &tab->hair_physics);
        ImGui::BeginDisabled(!tab->hair_physics);
        ImGui::SliderFloat("Swing", &tab->hair_swing, 0.0f, MeshDocument::HAIR_SWING_MAX, "%.2f");
        ImGui::EndDisabled();
        ImGui::Checkbox("Turn Head", &tab->idle.turn_head);
        ImGui::EndDisabled();
        if (!tab->character) ImGui::TextDisabled("Hair physics runs in Character mode.");
    }

    char materials_header[48];
    std::vector<Guid>& mats = tab->materials;
    const uint32_t material_count = std::max<uint32_t>(tab->mesh_stats.slots, (uint32_t)mats.size());
    std::snprintf(materials_header, sizeof(materials_header), "Materials (%u)###materials", material_count);
    if (ui_category(materials_header)) {
        const bool locked = tab->locked(ctx);
        if (locked) ImGui::BeginDisabled();
        if (material_count == 0) ImGui::TextDisabled("No material slots");
        bool changed = false;
        const auto slot_label = [&](uint32_t p_slot) {
            return mesh_slot_label(tab->slot_names, p_slot) + (p_slot < tab->mesh_stats.slots ? ":" : " (unused):");
        };
        float label_w = 0.0f;
        for (uint32_t i = 0; i < material_count; ++i) label_w = std::max(label_w, ImGui::CalcTextSize(slot_label(i).c_str()).x);
        label_w = std::min(label_w, ImGui::GetContentRegionAvail().x * SLOT_LABEL_SHARE);
        for (uint32_t i = 0; i < material_count; ++i) {
            char id[32];
            std::snprintf(id, sizeof(id), "###mesh_material_%u", i);
            Guid m = i < mats.size() ? mats[i] : Guid{};
            const ImVec2 row_min = ImGui::GetCursorScreenPos();
            const ImVec2 row_max(row_min.x + ImGui::GetContentRegionAvail().x, row_min.y + ImGui::GetFrameHeightWithSpacing());
            if (i < tab->mesh_stats.slots && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(row_min, row_max)) tab->hover_slot(i);

            const AssetRegistry::Entry* entry = ctx.assets && ctx.view_asset ? ctx.assets->find(m) : nullptr;
            ImGui::PushID((int)i);
            ImGui::BeginDisabled(!entry);
            if (ImGui::Button(ICON_FA_PEN "##edit_material", ImVec2(ImGui::GetFrameHeight(), 0.0f))) ctx.view_asset(AssetType::MATERIAL, m, entry->path);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Edit this material");
            ImGui::PopID();
            ImGui::SameLine();
            const float label_x = ImGui::GetCursorPosX();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(ui_ellipsize(slot_label(i).c_str(), label_w).c_str());
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Slot %u: %s", i, mesh_slot_label(tab->slot_names, i).c_str());
            ImGui::SameLine(label_x + label_w + ImGui::GetStyle().ItemSpacing.x);
            if (asset_field(ctx, nullptr, id, m, AssetType::MATERIAL)) {
                if (i >= mats.size()) mats.resize(i + 1);
                mats[i] = m;
                changed = true;
            }
        }
        while (changed && !mats.empty() && !mats.back().valid()) mats.pop_back();
        if (tab->materials_dirty()) ImGui::TextDisabled("Save (Ctrl+S) to apply the materials to the scene.");
        if (locked) ImGui::EndDisabled();
    }

    ui_category_flush();
    _draw_warnings(ctx);
    ui_field_pop_style();
}

}
