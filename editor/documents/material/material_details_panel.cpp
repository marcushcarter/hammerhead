#include <editor/documents/material/material_details_panel.h>
#include <core/assets/asset_store.h>
#include <editor/documents/material/material_document.h>
#include <editor/assets/browser/asset_field.h>
#include <editor/ui/ui_widgets.h>
#include <core/rendering/renderer.h>
#include <imgui.h>

namespace hh {

static bool _is_color(EditorContext& ctx, Guid p_texture)
{
    const Texture* texture = p_texture.valid() && ctx.renderer ? ctx.renderer->resources.textures.get(p_texture) : nullptr;
    return texture && texture->image.format == VK_FORMAT_BC7_SRGB_BLOCK;
}

static bool _scaled_map(EditorContext& ctx, const char* p_map_label, const char* p_scale_label, const char* p_value_label, const char* p_id, Guid& r_texture, TextureChannel& r_channel, float& r_value, float p_default)
{
    const bool had = r_texture.valid();
    bool changed = asset_field(ctx, p_map_label, p_id, r_texture, AssetType::TEXTURE, nullptr, had ? &r_channel : nullptr);
    if (had != r_texture.valid()) r_value = had ? p_default : 1.0f;
    ImGui::PushID(p_id);
    changed |= ImGui::SliderFloat(r_texture.valid() ? p_scale_label : p_value_label, &r_value, 0.0f, 1.0f);
    ImGui::PopID();
    return changed;
}

static bool _color(const char* p_label, glm::vec3& r_color)
{
    return ui_color(p_label, &r_color.x);
}

static bool _base_color(EditorContext& ctx, MaterialAsset& r_m)
{
    bool changed = _color("Base Color", r_m.color);
    changed |= asset_field(ctx, "Base Color Map", "###mat_base_tex", r_m.base_color_texture, AssetType::TEXTURE);
    return changed;
}

static bool _surface(EditorContext& ctx, MaterialAsset& r_m)
{
    const MaterialParams defaults;
    bool changed = asset_field(ctx, "Normal Map", "###mat_normal_tex", r_m.normal_texture, AssetType::TEXTURE);
    if (r_m.normal_texture.valid()) changed |= ImGui::SliderFloat("Normal Scale", &r_m.normal_scale, 0.0f, 1.0f);
    if (r_m.has_roughness()) changed |= _scaled_map(ctx, "Roughness Map", "Roughness Scale", "Roughness", "###mat_rough_tex", r_m.roughness_texture, r_m.roughness_channel, r_m.roughness, defaults.roughness);
    if (r_m.has_metallic()) changed |= _scaled_map(ctx, "Metallic Map", "Metallic Scale", "Metallic", "###mat_metal_tex", r_m.metallic_texture, r_m.metallic_channel, r_m.metallic, defaults.metallic);
    changed |= asset_field(ctx, "AO Map", "###mat_ao_tex", r_m.ao_texture, AssetType::TEXTURE, nullptr, r_m.ao_texture.valid() ? &r_m.ao_channel : nullptr);
    if (r_m.ao_texture.valid()) changed |= ImGui::SliderFloat("AO Scale", &r_m.ao_scale, 0.0f, 1.0f);
    return changed;
}

static bool _eye(MaterialAsset& r_m)
{
    bool changed = _color("Iris Color", r_m.iris_color);
    changed |= _color("Iris Inner Color", r_m.iris_inner_color);
    changed |= ImGui::SliderFloat("Iris Blend", &r_m.iris_blend, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Iris Size", &r_m.iris_size, 0.8f, 1.2f);
    changed |= ImGui::SliderFloat("Iris Ring", &r_m.iris_ring, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Iris Ring Softness", &r_m.iris_ring_softness, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Iris Center U", &r_m.iris_center_u, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Iris Center V", &r_m.iris_center_v, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Iris Radius", &r_m.iris_radius, 0.01f, 0.5f);
    changed |= ImGui::SliderFloat("Iris Depth", &r_m.iris_depth, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Pupil Size", &r_m.pupil_size, 0.05f, 0.95f);
    changed |= ImGui::SliderFloat("Iris Caustic", &r_m.iris_caustic, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Cornea Roughness", &r_m.cornea_roughness, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Sclera Roughness", &r_m.sclera_roughness, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Cornea Bulge", &r_m.cornea_bulge, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Wetness", &r_m.wetness, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Vein Softness", &r_m.vein_softness, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Corner Redness", &r_m.corner_redness, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("Lid Shadow", &r_m.lid_shadow, 0.0f, 1.0f);
    return changed;
}

static bool _hair(EditorContext& ctx, MaterialAsset& r_m)
{
    bool changed = _color("Hair Color", r_m.color);
    const bool had_flow = r_m.flow_texture.valid();
    changed |= asset_field(ctx, "Flow Map", "###mat_flow_tex", r_m.flow_texture, AssetType::TEXTURE);
    if (!had_flow && r_m.flow_texture.valid() && r_m.color == glm::vec3(1.0f)) r_m.color = DEFAULT_HAIR_COLOR;
    changed |= asset_field(ctx, "Anisotropy Map", "###mat_anisotropy_tex", r_m.anisotropy_texture, AssetType::TEXTURE);
    changed |= ImGui::SliderFloat("Anisotropy", &r_m.anisotropy, 0.0f, 1.0f);
    if (r_m.flow_texture.valid()) changed |= ImGui::Checkbox("Baked Strands", &r_m.hair_strips);
    if (r_m.flow_texture.valid() && r_m.hair_strips) {
        changed |= asset_field(ctx, "Base Color Map", "###mat_base_tex", r_m.base_color_texture, AssetType::TEXTURE);
        changed |= ImGui::SliderFloat("Lock Shadow", &r_m.root_darkening, 0.0f, 1.0f);
    } else if (r_m.flow_texture.valid()) {
        changed |= ImGui::SliderFloat("Strand Variation", &r_m.strand_variation, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Root Darkening", &r_m.root_darkening, 0.0f, 1.0f);
    } else {
        changed |= asset_field(ctx, "Base Color Map", "###mat_base_tex", r_m.base_color_texture, AssetType::TEXTURE);
    }
    changed |= ImGui::SliderFloat("Specular", &r_m.hair_specular, 0.0f, 2.0f);
    changed |= ImGui::SliderFloat("Backlight", &r_m.hair_backlight, 0.0f, 1.0f);
    return changed;
}

static bool _foliage(EditorContext& ctx, MaterialAsset& r_m)
{
    bool changed = ImGui::SliderFloat("Backlight", &r_m.backlight, 0.0f, 1.0f);
    if (r_m.backlight <= 0.0f) return changed;
    changed |= _color("Backlight Color", r_m.backlight_color);
    changed |= asset_field(ctx, "Backlight Map", "###mat_backlight_tex", r_m.backlight_texture, AssetType::TEXTURE, nullptr, r_m.backlight_texture.valid() ? &r_m.backlight_channel : nullptr);
    return changed;
}

static bool _model_section(EditorContext& ctx, MaterialAsset& r_m, bool p_open)
{
    const ShadingModel model = r_m.active_model();
    const char* label = model == ShadingModel::DEFAULT_LIT ? "Surface" : shading_model_name(model);
    if (p_open) {
        ImGui::PushID(label);
        ImGui::GetStateStorage()->SetBool(ImGui::GetID("##open"), true);
        ImGui::PopID();
    }
    if (!ui_category(label)) return false;
    bool changed = model == ShadingModel::HAIR ? _hair(ctx, r_m) : _base_color(ctx, r_m);
    if (model == ShadingModel::EYE) changed |= _eye(r_m);
    if (model == ShadingModel::FOLIAGE) changed |= _foliage(ctx, r_m);
    if (model == ShadingModel::SKIN) {
        changed |= ImGui::SliderFloat("Scatter Radius", &r_m.scatter_radius, 0.0f, 20.0f, "%.1f mm");
        changed |= ImGui::SliderFloat("Translucency", &r_m.translucency, 0.0f, 1.0f);
        changed |= ImGui::SliderFloat("Oiliness", &r_m.oiliness, 0.0f, 2.0f);
        changed |= ImGui::SliderFloat("Melanin", &r_m.melanin, -1.0f, 1.0f);
        changed |= ImGui::SliderFloat("Redness", &r_m.redness, -1.0f, 1.0f);
        changed |= asset_field(ctx, "Skin Map", "###mat_skin_tex", r_m.skin_texture, AssetType::TEXTURE);
        if (r_m.skin_texture.valid()) changed |= ImGui::SliderFloat("Skin Variation", &r_m.skin_variation, 0.0f, 1.0f);
        changed |= asset_field(ctx, "Pore Map", "###mat_pore_tex", r_m.pore_texture, AssetType::TEXTURE);
        if (r_m.pore_texture.valid()) {
            changed |= ImGui::SliderFloat("Pore Strength", &r_m.pore_scale, 0.0f, 1.0f);
            changed |= ImGui::SliderFloat("Pore Tiles", &r_m.pore_tiles, 1.0f, 255.0f, "%.0f");
        }
        changed |= asset_field(ctx, "Face Mask", "###mat_face_mask_tex", r_m.face_mask_texture, AssetType::TEXTURE);
        if (r_m.face_mask_texture.valid()) {
            changed |= _color("Blush Color", r_m.blush_color);
            changed |= ImGui::SliderFloat("Blush", &r_m.blush, 0.0f, 1.0f);
            changed |= asset_field(ctx, "Wrinkle Map", "###mat_wrinkle_tex", r_m.wrinkle_texture, AssetType::TEXTURE);
            if (r_m.wrinkle_texture.valid()) changed |= ImGui::SliderFloat("Wrinkle Scale", &r_m.wrinkle_scale, 0.0f, 1.0f);
        }
    }
    if (r_m.has_surface()) changed |= _surface(ctx, r_m);
    return changed;
}

void MaterialDetailsPanel::_draw_warnings(EditorContext& ctx)
{
    MaterialAsset& m = tab->material;

    if (m.alpha_mode == AlphaMode::MASKED && !m.mask_texture.valid()) {
        ui_warning("Masked with no mask texture: renders as opaque");
    }
    if (m.active_model() == ShadingModel::HAIR && _is_color(ctx, m.flow_texture)) ui_warning("Flow Map is imported as Color: set its usage to Linear");
    if (m.active_model() == ShadingModel::HAIR && _is_color(ctx, m.anisotropy_texture)) ui_warning("Anisotropy Map is imported as Color: set its usage to Linear");
    if (m.active_model() == ShadingModel::SKIN) {
        if (_is_color(ctx, m.face_mask_texture)) ui_warning("Face Mask is imported as Color: set its usage to Linear");
        if (_is_color(ctx, m.skin_texture)) ui_warning("Skin Map is imported as Color: set its usage to Linear");
        if (_is_color(ctx, m.pore_texture)) ui_warning("Pore Map is imported as Color: set its usage to Normal");
        if (_is_color(ctx, m.wrinkle_texture)) ui_warning("Wrinkle Map is imported as Color: set its usage to Normal");
    }
    if (m.active_model() == ShadingModel::FOLIAGE) {
        if (!m.two_sided) ui_warning("Foliage without Two Sided: single-plane leaves vanish from behind");
        if (_is_color(ctx, m.backlight_texture)) ui_warning("Backlight Map is imported as Color: set its usage to Mask");
    }
    if (m.has_surface()) {
        if (_is_color(ctx, m.normal_texture)) ui_warning("Normal Map is imported as Color: set its usage to Normal");
        if (m.has_roughness() && _is_color(ctx, m.roughness_texture)) ui_warning("Roughness Map is imported as Color: set its usage to Mask");
        if (m.has_metallic() && _is_color(ctx, m.metallic_texture)) ui_warning("Metallic Map is imported as Color: set its usage to Mask");
        if (_is_color(ctx, m.ao_texture)) ui_warning("AO Map is imported as Color: set its usage to Mask");
    }
}

void MaterialDetailsPanel::draw_contents(EditorContext& ctx)
{
    if (!tab) return;
    MaterialAsset& m = tab->material;
    const ShadingModel previous = m.active_model();
    bool changed = false;
    ui_field_push_style();

    if (ui_category("Material")) {
        if (m.alpha_mode != AlphaMode::BLEND && ImGui::BeginCombo("Shading Model", shading_model_name(m.shading_model))) {
            for (uint8_t i = 0; i < (uint8_t)ShadingModel::COUNT; ++i) {
                if (ImGui::Selectable(shading_model_name((ShadingModel)i), i == (uint8_t)m.shading_model)) {
                    m.shading_model = (ShadingModel)i;
                    if (m.shading_model == ShadingModel::FOLIAGE) m.two_sided = true;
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
        if (m.alpha_mode != AlphaMode::BLEND) changed |= ImGui::Checkbox("Cast Shadows", &m.cast_shadows);
    }

    changed |= _model_section(ctx, m, m.active_model() != previous);

    if (m.alpha_mode == AlphaMode::MASKED && ui_category("Masking")) {
        changed |= asset_field(ctx, "Mask Texture", "###mat_mask_tex", m.mask_texture, AssetType::TEXTURE, nullptr, m.mask_texture.valid() ? &m.mask_channel : nullptr);
        changed |= ImGui::SliderFloat("Alpha Cutoff", &m.alpha_cutoff, 0.0f, 1.0f);
    }

    if (m.alpha_mode == AlphaMode::BLEND && ui_category("Translucency")) {
        changed |= ImGui::SliderFloat("Opacity", &m.opacity, 0.0f, 1.0f);
        changed |= asset_field(ctx, "Opacity Texture", "###mat_opacity_tex", m.mask_texture, AssetType::TEXTURE, nullptr, m.mask_texture.valid() ? &m.mask_channel : nullptr);
    }

    ui_category_flush();
    _draw_warnings(ctx);
    ui_field_pop_style();

    if (changed && ctx.store) ctx.store->material_set(m);
}

}
