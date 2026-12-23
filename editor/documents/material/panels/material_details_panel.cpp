#include <editor/documents/material/panels/material_details_panel.h>
#include <editor/documents/material/material_document.h>
#include <editor/assets/asset_field.h>
#include <editor/ui/ui_widgets.h>
#include <core/rendering/renderer.h>
#include <imgui.h>

namespace hh {

void MaterialDetailsPanel::_draw_warnings(EditorContext& ctx)
{
    Material& m = tab->material;

    if (m.alpha_mode == AlphaMode::MASKED && !m.mask_texture.valid()) {
        ui_warning("Masked with no mask texture: renders as opaque");
    }
    if (m.alpha_mode == AlphaMode::BLEND && m.shading_model != ShadingModel::DEFAULT_LIT) {
        ui_warning("Transparent materials always shade as Default Lit");
    }
    if (m.shading_model == ShadingModel::HAIR && m.flow_texture.valid() && ctx.renderer) {
        const Texture* flow = ctx.renderer->textures.get(m.flow_texture);
        if (flow && flow->image.format == VK_FORMAT_BC7_SRGB_BLOCK) ui_warning("Flow Map is imported as Color: set its usage to Linear");
    }
}

void MaterialDetailsPanel::draw_contents(EditorContext& ctx)
{
    if (!tab) return;
    Material& m = tab->material;
    bool changed = false;
    ui_field_push_style();

    if (ui_category("Info")) tab->draw_info();

    if (ui_category("Material")) {
        if (ImGui::BeginCombo("Shading Model", shading_model_name(m.shading_model))) {
            for (uint8_t i = 0; i < (uint8_t)ShadingModel::COUNT; ++i) {
                if (ImGui::Selectable(shading_model_name((ShadingModel)i), i == (uint8_t)m.shading_model)) {
                    m.shading_model = (ShadingModel)i;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::BeginCombo("Alpha Mode", alpha_mode_name(m.alpha_mode))) {
            for (int i = (int)AlphaMode::NONE; i <= (int)AlphaMode::BLEND; ++i) {
                if (ImGui::Selectable(alpha_mode_name((AlphaMode)i), i == (int)m.alpha_mode)) {
                    m.alpha_mode = (AlphaMode)i;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        changed |= ImGui::Checkbox("Two Sided", &m.two_sided);
    }

    if (ui_category("Surface")) {
        const bool hair = m.shading_model == ShadingModel::HAIR && m.alpha_mode != AlphaMode::BLEND;
        if (!hair) changed |= ImGui::ColorEdit3("Base Color", &m.color.x, ImGuiColorEditFlags_NoInputs);
        ImGui::BeginDisabled(hair && m.flow_texture.valid());
        changed |= asset_field(ctx, "Base Color Texture", "###mat_base_tex", m.base_color_texture, AssetType::TEXTURE);
        ImGui::EndDisabled();
    }

    if (m.shading_model == ShadingModel::EYE && ui_category("Eye")) {
        changed |= ImGui::ColorEdit3("Iris Color", &m.iris_color.x, ImGuiColorEditFlags_NoInputs);
        changed |= ImGui::SliderFloat("Iris Center U", &m.iris_center_u, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Iris Center V", &m.iris_center_v, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Iris Radius", &m.iris_radius, 0.01f, 0.5f);
        changed |= ImGui::SliderFloat("Iris Depth", &m.iris_depth, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Pupil Size", &m.pupil_size, 0.05f, 0.95f);
    }

    if (m.shading_model == ShadingModel::HAIR && ui_category("Hair")) {
        changed |= ImGui::ColorEdit3("Hair Color", &m.hair_color.x, ImGuiColorEditFlags_NoInputs);
        const bool had_flow = m.flow_texture.valid();
        if (asset_field(ctx, "Flow Map", "###mat_flow_tex", m.flow_texture, AssetType::TEXTURE)) {
            changed = true;
            if (!had_flow && m.flow_texture.valid() && m.hair_color == glm::vec3(1.0f)) m.hair_color = MaterialParams{}.hair_color;
        }
        ImGui::BeginDisabled(!m.flow_texture.valid());
        changed |= ImGui::SliderFloat("Strand Variation", &m.strand_variation, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Root Darkening", &m.root_darkening, 0.0f, 1.0f);
        ImGui::EndDisabled();
    }

    if (m.alpha_mode == AlphaMode::MASKED && ui_category("Masking")) {
        changed |= asset_field(ctx, "Mask Texture", "###mat_mask_tex", m.mask_texture, AssetType::TEXTURE, nullptr, &m.mask_channel);
        changed |= ImGui::SliderFloat("Alpha Cutoff", &m.alpha_cutoff, 0.0f, 1.0f);
    }

    if (m.alpha_mode == AlphaMode::BLEND && ui_category("Translucency")) {
        changed |= ImGui::SliderFloat("Opacity", &m.opacity, 0.0f, 1.0f);
        changed |= asset_field(ctx, "Opacity Texture", "###mat_opacity_tex", m.mask_texture, AssetType::TEXTURE, nullptr, &m.mask_channel);
    }

    ui_category_flush();
    _draw_warnings(ctx);
    ui_field_pop_style();

    if (changed && ctx.renderer) ctx.renderer->materials.set(m);
}

}
