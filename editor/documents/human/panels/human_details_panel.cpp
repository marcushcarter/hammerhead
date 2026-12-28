#include <editor/documents/human/panels/human_details_panel.h>
#include <editor/documents/human/human_document.h>
#include <core/base/strings.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>
#include <string_view>

namespace hh {

void HumanDetailsPanel::draw_contents(EditorContext& ctx)
{
    if (!tab) return;
    if (ui_category("Info")) {
        const MeshStats& s = tab->mesh_stats;
        tab->draw_info();
        ImGui::Text("Base Human: %u", tab->asset.base);
        if (s.vertices) {
            ImGui::Text("Vertices: %s", fmt_count(s.vertices));
            ImGui::Text("Triangles: %s", fmt_count(s.triangles));
            ImGui::Text("Material Slots: %u", s.slots);
            ImGui::Text("Joints: %u", s.joints);
            ImGui::Text("Face Shapes: %u", s.morphs);
        }
    }
    ui_category("Preview");
    bool revert = false;
    HumanPhenotype& p = tab->asset.phenotype;
    if (ui_category("Phenotype", nullptr, p != HumanPhenotype{} ? &revert : nullptr)) {
        ImGui::SliderFloat("Gender", &p.gender, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("0 is male, 1 is female");
        ImGui::SliderFloat("Age", &p.age, HumanPhenotype::AGE_MIN, HumanPhenotype::AGE_MAX, "%.0f years", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Muscle", &p.muscle, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Weight", &p.weight, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Height", &p.height, HumanPhenotype::HEIGHT_MIN, HumanPhenotype::HEIGHT_MAX, "%.0f cm", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Proportions", &p.proportions, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("0 is ideal, 1 is uncommon");
    }
    if (revert) p = {};

    HumanBody& body = tab->asset.body;
    if (ui_category("Body", nullptr, body != HumanBody{} ? &revert : nullptr)) {
        ui_section_label("Chest");
        ImGui::BeginDisabled(p.gender <= 0.0f);
        ImGui::SliderFloat("Size", &body.chest_size, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Firmness", &body.chest_firmness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        if (p.gender <= 0.0f && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Needs Gender above 0. A male chest follows Muscle and Weight");
        const char* group = nullptr;
        for (size_t i = 0; i < HumanBody::PART_COUNT; i++) {
            const HumanBody::Part& part = HumanBody::PARTS[i];
            if (!group || std::string_view(group) != part.group) ui_section_label(part.group);
            group = part.group;
            ImGui::SliderFloat(part.label, &body.parts[i], -1.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        }
    }
    if (revert) body = {};
    if (ui_category("Eyes") && ImGui::ColorEdit3("Color", &tab->asset.eye_color.x, ImGuiColorEditFlags_NoInputs)) tab->apply(ctx);
}

}
