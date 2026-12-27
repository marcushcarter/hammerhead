#include <editor/documents/particle/panels/particle_details_panel.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/tools/script_editor/script_editor_panel.h>
#include <core/rendering/renderer.h>
#include <editor/assets/asset_field.h>
#include <editor/assets/asset_registry.h>
#include <editor/ui/ui_widgets.h>
#include <editor/assets/thumbnail_cache.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/ui/ui_style.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <cfloat>
#include <algorithm>
#include <cstdio>

namespace hh {

template <typename E>
static void _enum_combo(const char* p_label, E& r_value, const char* (*p_name)(E))
{
    if (!ImGui::BeginCombo(p_label, p_name(r_value))) return;
    for (uint8_t i = 0; i < (uint8_t)E::COUNT; ++i) {
        if (ImGui::Selectable(p_name((E)i), (E)i == r_value)) r_value = (E)i;
    }
    ImGui::EndCombo();
}

void ParticleDetailsPanel::_draw_atlas(EditorContext& ctx)
{
    ParticleAsset& a = tab->asset;
    int32_t& cell = tab->cell;
    const Material* material = nullptr;
    if (ctx.renderer) {
        const auto it = ctx.renderer->resources.materials.by_guid.find(a.material);
        if (it != ctx.renderer->resources.materials.by_guid.end()) material = &it->second.material;
    }
    const Guid guid = !material ? Guid{} : material->base_color_texture.valid() ? material->base_color_texture : material->mask_texture;
    if (guid.valid()) ctx.renderer->resources.textures.require(guid);
    const Texture* texture = guid.valid() ? ctx.renderer->resources.textures.get(guid) : nullptr;
    const VkImageView view = texture && ctx.thumbnails ? ctx.thumbnails->get(ctx, guid, AssetType::TEXTURE) : VK_NULL_HANDLE;
    const VkDescriptorSet set = view && ctx.imgui ? ctx.imgui->texture_cache.get(view) : VK_NULL_HANDLE;
    if (!set || !texture->extent.width || !texture->extent.height) {
        _drag = Drag::NONE;
        ImGui::TextDisabled("Needs a material with a Base Color Map");
        return;
    }

    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Drag a box around each leaf. Each particle picks one. Click shows it, right-click removes it.");
    ImGui::PopTextWrapPos();

    const float aspect = (float)texture->extent.width / (float)texture->extent.height;
    const float width = ImMax(ImFloor(ImGui::GetContentRegionAvail().x), 1.0f);
    const ImVec2 size(width, ImMax(ImFloor(width / aspect), 1.0f));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 end(origin.x + size.x, origin.y + size.y);
    ImGui::InvisibleButton("##particle_atlas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetMousePos();
    const glm::vec2 uv = glm::clamp(glm::vec2((mouse.x - origin.x) / size.x, (mouse.y - origin.y) / size.y), glm::vec2(0.0f), glm::vec2(1.0f));
    const glm::vec2 grab(GRAB_PX / size.x, GRAB_PX / size.y);

    int32_t hit = -1;
    bool corner = false;
    glm::vec2 opposite(0.0f);
    if (_drag == Drag::NONE && hovered) {
        for (int32_t i = (int32_t)a.cells.size() - 1; i >= 0 && !corner; --i) {
            const ParticleCell& c = a.cells[i];
            for (int k = 0; k < 4 && !corner; ++k) {
                const glm::vec2 p((k & 1) ? c.max.x : c.min.x, (k & 2) ? c.max.y : c.min.y);
                if (std::abs(uv.x - p.x) > grab.x || std::abs(uv.y - p.y) > grab.y) continue;
                hit = i;
                corner = true;
                opposite = c.min + c.max - p;
            }
            if (hit < 0 && uv.x >= c.min.x && uv.x <= c.max.x && uv.y >= c.min.y && uv.y <= c.max.y) hit = i;
        }
        if (hit >= 0) ImGui::SetMouseCursor(corner ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeAll);
        if (hit >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            a.cells.erase(a.cells.begin() + hit);
            cell = ParticleBatch::RANDOM_CELL;
            hit = -1;
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            _grab = uv;
            if (hit >= 0) {
                cell = hit;
                _start = a.cells[hit];
                _anchor = opposite;
                _drag = corner ? Drag::RESIZE : Drag::MOVE;
            } else if (a.cells.size() < ParticleAsset::MAX_CELLS) {
                a.atlas_aspect = aspect;
                a.cells.push_back({ uv, uv });
                cell = (int32_t)a.cells.size() - 1;
                _anchor = uv;
                _drag = Drag::CREATE;
            }
        }
    }

    if (_drag != Drag::NONE && (cell < 0 || cell >= (int32_t)a.cells.size())) _drag = Drag::NONE;
    if (_drag != Drag::NONE) {
        ParticleCell& c = a.cells[cell];
        if (_drag == Drag::MOVE) {
            const glm::vec2 offset = glm::clamp(uv - _grab, -_start.min, glm::vec2(1.0f) - _start.max);
            c = { _start.min + offset, _start.max + offset };
        } else {
            c = { glm::min(_anchor, uv), glm::max(_anchor, uv) };
        }
        if (c != _start || _drag == Drag::CREATE) a.atlas_aspect = aspect;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const glm::vec2 extent = c.max - c.min;
            if (extent.x < ParticleAsset::MIN_CELL || extent.y < ParticleAsset::MIN_CELL) {
                if (_drag == Drag::CREATE) {
                    a.cells.erase(a.cells.begin() + cell);
                    cell = ParticleBatch::RANDOM_CELL;
                } else {
                    c = _start;
                }
            }
            _drag = Drag::NONE;
        }
    }

    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(origin, end, true);
    dl->AddRectFilled(origin, end, ui.color.sunken);
    dl->AddImage((ImTextureID)set, origin, end);
    for (int32_t i = 0; i < (int32_t)a.cells.size(); ++i) {
        const ParticleCell& c = a.cells[i];
        const ImVec2 p0(origin.x + c.min.x * size.x, origin.y + c.min.y * size.y);
        const ImVec2 p1(origin.x + c.max.x * size.x, origin.y + c.max.y * size.y);
        const bool chosen = i == cell;
        if (i == hit || chosen) dl->AddRectFilled(p0, p1, ui.color.accent_soft);
        dl->AddRect(p0, p1, chosen ? ui.color.accent : ui.color.text, 0.0f, 0, chosen ? 2.0f : 1.0f);
        char label[8];
        std::snprintf(label, sizeof(label), "%d", i + 1);
        dl->AddText(ImVec2(p0.x + 3.0f, p0.y + 1.0f), ui.color.text, label);
    }
    dl->PopClipRect();

    if (a.cells.empty()) {
        ImGui::TextDisabled("No boxes: uses the whole texture");
        return;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%d %s", (int)a.cells.size(), a.cells.size() == 1 ? "leaf" : "leaves");
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        a.cells.clear();
        cell = ParticleBatch::RANDOM_CELL;
        _drag = Drag::NONE;
    }
}

void ParticleDetailsPanel::_draw_warnings(EditorContext& ctx)
{
    const ParticleAsset& a = tab->asset;
    if (!a.material.valid()) {
        ui_warning("No material, so this draws as a plain quad");
        return;
    }
    if (!ctx.renderer) return;
    const auto it = ctx.renderer->resources.materials.by_guid.find(a.material);
    if (it == ctx.renderer->resources.materials.by_guid.end()) {
        ui_warning("This material isn't loaded");
        return;
    }
    const Material& m = it->second.material;
    if (m.alpha_mode == AlphaMode::BLEND) ui_warning("Transparent materials aren't supported on particles yet: it draws as Masked");
    const ShadingModel model = m.active_model();
    if (model == ShadingModel::EYE || model == ShadingModel::HAIR || model == ShadingModel::SKIN) ui_warning("%s materials draw as Default Lit on particles", shading_model_name(model));
}

void ParticleDetailsPanel::draw_contents(EditorContext& ctx)
{
    if (!tab) return;
    ParticleAsset& a = tab->asset;
    ui_field_push_style();

    if (ui_category("Info")) tab->draw_info();

    if (tab->test.simulate && ui_category("Simulate")) {
        ParticleTest& t = tab->test;
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Test settings for this tab. Not saved in the asset.");
        ImGui::PopTextWrapPos();
        ImGui::SliderFloat("Leaves / sec", &t.rate, 0.0f, 500.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Lifetime", &t.lifetime, 1.0f, 30.0f, "%.1f s", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Drop Height", &t.height, 0.5f, 15.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Drop Radius", &t.radius, 0.0f, 10.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Wind Heading", &t.wind_heading, -180.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Wind Speed", &t.wind_speed, 0.0f, 30.0f, "%.1f m/s", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Gust Strength", &t.gust_strength, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("Ground", &t.ground);
        ImGui::Checkbox("Test Rock", &t.rock);
    }

    if (ui_category("Shape")) {
        _enum_combo("Shape", a.shape, particle_shape_name);
        _enum_combo("Facing", a.facing, particle_facing_name);
        ImGui::DragFloatRange2("Size", &a.size.x, &a.size.y, 0.001f, ParticleAsset::MIN_SIZE, ParticleAsset::MAX_SIZE, "%.3f m", "%.3f m", ImGuiSliderFlags_AlwaysClamp);
        if (a.shape == ParticleShape::BENT_QUAD) {
            ImGui::DragFloatRange2("Bend", &a.bend.x, &a.bend.y, 0.5f, -ParticleAsset::MAX_BEND_DEG, ParticleAsset::MAX_BEND_DEG, "%.0f deg", "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
            int segments = (int)a.segments;
            if (ImGui::SliderInt("Segments", &segments, 1, (int)ParticleAsset::MAX_SEGMENTS, "%d", ImGuiSliderFlags_AlwaysClamp)) a.segments = (uint32_t)segments;
        }
    }

    if (ui_category("Material")) {
        const AssetRegistry::Entry* entry = ctx.assets && ctx.view_asset ? ctx.assets->find(a.material) : nullptr;
        ImGui::BeginDisabled(!entry);
        if (ImGui::Button(ICON_FA_PEN "##edit_material", ImVec2(ImGui::GetFrameHeight(), 0.0f))) ctx.view_asset(AssetType::MATERIAL, a.material, entry->path);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Edit this material");
        ImGui::SameLine();
        asset_field(ctx, nullptr, "###particle_material", a.material, AssetType::MATERIAL);
        ImGui::ColorEdit3("Tint A", &a.tint_a.x, ImGuiColorEditFlags_NoInputs);
        ImGui::ColorEdit3("Tint B", &a.tint_b.x, ImGuiColorEditFlags_NoInputs);
    }

    if (ui_category("Script")) {
        if (ImGui::Button(a.code.empty() ? ICON_FA_PLUS "  Add Script###script" : ICON_FA_CODE "  Edit Script###script", ImVec2(-FLT_MIN, 0.0f))) {
            ScriptEditorPanel::add_script(*tab);
            if (ctx.open_editor_tab) ctx.open_editor_tab();
        }
        if (ctx.particle_scripts) {
            if (ctx.particle_scripts->failed(tab->guid)) ui_warning("Script has errors: see the Script tab");
            else ImGui::TextDisabled("%s", ctx.particle_scripts->status(ctx, tab->guid, a.code));
        }
    }

    if (ui_category("Atlas")) _draw_atlas(ctx);

    ui_category_flush();
    _draw_warnings(ctx);
    ui_field_pop_style();
}

}
