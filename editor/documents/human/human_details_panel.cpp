#include <editor/documents/human/human_details_panel.h>
#include <editor/documents/human/human_document.h>
#include <core/base/strings.h>
#include <editor/documents/scene/properties_panel.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/application/editor_resources.h>
#include <editor/assets/builtin/builtin_meshes.h>
#include <editor/assets/human/eye_presets.h>
#include <editor/assets/browser/thumbnail_cache.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <iterator>
#include <string_view>

namespace hh {

void HumanDetailsPanel::_draw_human()
{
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
}

void HumanDetailsPanel::_draw_body()
{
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
}

void HumanDetailsPanel::_draw_eyes(EditorContext& ctx)
{
    HumanEyes& eyes = tab->asset.eyes;
    bool changed = false;
    if (ui_category("Presets", nullptr, nullptr, true)) changed |= _draw_eye_presets(ctx);
    bool revert = false;
    if (ui_category("Eyes", nullptr, eyes != HumanEyes{} ? &revert : nullptr, true)) changed |= _draw_eye_values(ctx);
    if (revert) eyes = {};
    if (changed || revert) tab->apply(ctx);
}

static bool _tile(const char* p_id, const char* p_name, ImTextureID p_image, ImVec2 p_uv0, ImVec2 p_uv1, float p_size, float p_rounding, bool p_selected)
{
    const UiStyle& ui = ui_style();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 b(a.x + p_size, a.y + p_size);
    const bool clicked = ImGui::InvisibleButton(p_id, ImVec2(p_size, p_size));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (p_image) dl->AddImageRounded(p_image, a, b, p_uv0, p_uv1, IM_COL32_WHITE, p_rounding);
    else dl->AddRectFilled(a, b, ui.color.text_field, p_rounding);
    if (p_selected || hovered) dl->AddRect(a, b, p_selected ? ui.color.accent : ui.color.text_dim, p_rounding, 0, p_selected ? 2.0f : 1.0f);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", p_name);
    return clicked;
}

bool HumanDetailsPanel::_draw_eye_presets(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    HumanEyes& eyes = tab->asset.eyes;
    const VkImageView view = ctx.resources ? ctx.resources->eye_presets.image_view : VK_NULL_HANDLE;
    const ImTextureID image = view && ctx.imgui ? (ImTextureID)ctx.imgui->texture_cache.get(view) : (ImTextureID)0;
    const float gap = ui.space.md;
    const float size = ImMax(1.0f, ImFloor((ImGui::GetContentRegionAvail().x - gap * (EyePreset::COLUMNS - 1)) / EyePreset::COLUMNS));
    const ImVec2 cell(1.0f / EyePreset::COLUMNS, 1.0f / EYE_PRESET_ROWS);
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (uint32_t i = 0; i < EYE_PRESET_COUNT; i++) {
        const EyePreset& preset = EYE_PRESETS[i];
        const ImVec2 at((float)(i % EyePreset::COLUMNS) * cell.x, (float)(i / EyePreset::COLUMNS) * cell.y);
        if (i % EyePreset::COLUMNS) ImGui::SameLine();
        if (!_tile(preset.name, preset.name, image, at, ImVec2(at.x + cell.x, at.y + cell.y), size, ui.radius.md, eyes.same_iris(preset.eyes))) continue;
        eyes.set_iris(preset.eyes);
        changed = true;
    }
    ImGui::PopStyleVar();
    return changed;
}

bool HumanDetailsPanel::_draw_iris_patterns(EditorContext& ctx)
{
    static constexpr const char* NAMES[] = { "Natural", "Fine", "Coarse", "Ringed" };
    static_assert(std::size(NAMES) == HumanEyes::PATTERN_COUNT);
    static constexpr float IRIS_RADIUS = 0.23f;
    const float gap = ui_style().space.md;
    const float size = ImMax(1.0f, ImFloor((ImGui::GetContentRegionAvail().x - gap * (HumanEyes::PATTERN_COUNT - 1)) / HumanEyes::PATTERN_COUNT));
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (uint32_t i = 0; i < HumanEyes::PATTERN_COUNT; i++) {
        const VkImageView view = ctx.thumbnails ? ctx.thumbnails->get(ctx, BuiltinMeshes::HUMAN_IRISES[i], AssetType::TEXTURE) : VK_NULL_HANDLE;
        const ImTextureID image = view && ctx.imgui ? (ImTextureID)ctx.imgui->texture_cache.get(view) : (ImTextureID)0;
        if (i) ImGui::SameLine();
        if (!_tile(NAMES[i], NAMES[i], image, ImVec2(0.5f - IRIS_RADIUS, 0.5f - IRIS_RADIUS), ImVec2(0.5f + IRIS_RADIUS, 0.5f + IRIS_RADIUS), size, size * 0.5f, tab->asset.eyes.pattern == i)) continue;
        tab->asset.eyes.pattern = i;
        changed = true;
    }
    ImGui::PopStyleVar();
    return changed;
}

bool HumanDetailsPanel::_draw_eye_values(EditorContext& ctx)
{
    HumanEyes& e = tab->asset.eyes;
    ui_section_label("Iris");
    bool changed = _draw_iris_patterns(ctx);
    changed |= ui_color("Inner Color", &e.inner_color.x);
    changed |= ui_color("Outer Color", &e.outer_color.x);
    changed |= ImGui::SliderFloat("Blend", &e.blend, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("How far the inner color reaches outward");
    changed |= ImGui::SliderFloat("Iris Size", &e.iris_size, HumanEyes::IRIS_MIN, HumanEyes::IRIS_MAX, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ui_section_label("Pupil");
    changed |= ImGui::SliderFloat("Pupil Size", &e.pupil_size, HumanEyes::PUPIL_MIN, HumanEyes::PUPIL_MAX, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ui_section_label("Dark Ring");
    changed |= ImGui::SliderFloat("Strength", &e.ring, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::SliderFloat("Softness", &e.ring_softness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ui_section_label("White");
    changed |= ui_color("Tint", &e.white_color.x);
    changed |= ImGui::SliderFloat("Veins", &e.veins, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    return changed;
}

void HumanDetailsPanel::draw_contents(EditorContext& ctx)
{
    if (!tab) return;
    switch (tab->section) {
        case PropertiesTab::ASSET: _draw_human(); break;
        case PropertiesTab::BODY: _draw_body(); break;
        case PropertiesTab::EYES: _draw_eyes(ctx); break;
        default: ImGui::TextDisabled("Nothing here yet"); break;
    }
}

}
