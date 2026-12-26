#include <editor/documents/material/material_editor.h>
#include <core/rendering/renderer.h>
#include <core/scene/components.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/resource_viewer_panel.h>
#include <editor/assets/thumbnail_cache.h>
#include <editor/documents/document_manager.h>
#include <editor/documents/material/material_document.h>
#include <editor/documents/mesh/mesh_document.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/documents/scene/editor_selection.h>
#include <editor/ui/ui_widgets.h>
#include <IconsFontAwesome6.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cstdio>

namespace hh {

MaterialEditor::MaterialEditor() = default;
MaterialEditor::~MaterialEditor() = default;

void MaterialEditor::open(Guid p_guid, const std::filesystem::path& p_path)
{
    _pending = p_guid;
    _pending_path = p_path;
    _keep_open = true;
    _focused = true;
    _drawn_frame = ImGui::GetFrameCount();
}

MaterialDocument* MaterialEditor::_find(Guid p_guid) const
{
    if (document && document->guid == p_guid) return document.get();
    for (const auto& d : parked) if (d->guid == p_guid) return d.get();
    return nullptr;
}

void MaterialEditor::_open_pending(EditorContext& ctx)
{
    if (!_pending.valid()) return;
    const Guid guid = _pending;
    const std::filesystem::path path = std::move(_pending_path);
    _pending = {};
    _pending_path.clear();
    if (document && document->guid == guid) return;

    std::unique_ptr<MaterialDocument> next;
    const auto it = std::find_if(parked.begin(), parked.end(), [&](const auto& d) { return d->guid == guid; });
    if (it != parked.end()) {
        next = std::move(*it);
        parked.erase(it);
    } else {
        next = std::make_unique<MaterialDocument>();
        next->kind = MaterialDocument::KIND;
        next->guid = guid;
        next->path = path;
        if (next->create(ctx) != Error::OK) return;
        next->_created = true;
    }

    if (document) {
        if (document->dirty()) parked.push_back(std::move(document));
        else document->destroy(ctx);
    }
    document = std::move(next);
}

void MaterialEditor::_drop_deleted(EditorContext& ctx)
{
    if (!ctx.assets || ctx.assets->dirty) return;
    const auto deleted = [&](MaterialDocument& r_document) {
        if (const AssetRegistry::Entry* e = ctx.assets->find(r_document.guid)) {
            if (r_document.path != e->path) {
                r_document.path = e->path;
                r_document._refresh_title();
            }
            return false;
        }
        r_document.saved = r_document.material;
        r_document.destroy(ctx);
        return true;
    };
    if (document && deleted(*document)) document.reset();
    std::erase_if(parked, [&](const auto& d) { return deleted(*d); });
}

void MaterialEditor::release(EditorContext& ctx)
{
    if (document) document->destroy(ctx);
    document.reset();
    for (auto& d : parked) d->destroy(ctx);
    parked.clear();
    preview.destroy(ctx);
    _cooking = {};
    _pending = {};
    _pending_path.clear();
    _context_mesh = {};
    _keep_open = false;
    _focused = false;
}

void MaterialEditor::refresh(EditorContext& ctx)
{
    const auto reload = [&](MaterialDocument& r_document) {
        Material disk;
        if (disk.load(r_document.path) != Error::OK || disk.guid != r_document.guid) return;
        if (!r_document.dirty()) r_document.material = disk;
        r_document.saved = disk;
        if (ctx.renderer) ctx.renderer->resources.materials.set(r_document.material);
    };
    if (document) reload(*document);
    for (auto& d : parked) reload(*d);
}

bool MaterialEditor::dirty() const
{
    return document && document->dirty();
}

bool MaterialEditor::any_dirty() const
{
    return dirty() || std::any_of(parked.begin(), parked.end(), [](const auto& d) { return d->dirty(); });
}

bool MaterialEditor::takes_save() const
{
    return _focused && ImGui::GetFrameCount() - _drawn_frame <= 1 && dirty();
}

Error MaterialEditor::save(EditorContext& ctx)
{
    return dirty() ? document->save(ctx) : Error::OK;
}

void MaterialEditor::save_all(EditorContext& ctx)
{
    save(ctx);
    for (auto& d : parked) if (d->dirty()) d->save(ctx);
}

void MaterialEditor::revert(EditorContext& ctx)
{
    if (!dirty()) return;
    document->material = document->saved;
    if (ctx.renderer) ctx.renderer->resources.materials.set(document->material);
}

bool MaterialEditor::confirm_discard_all(EditorContext& ctx)
{
    if (dirty() && !DocumentManager::_confirm_discard(ctx, *document)) return false;
    for (auto& d : parked) if (d->dirty() && !DocumentManager::_confirm_discard(ctx, *d)) return false;
    return true;
}

void MaterialEditor::tick(EditorContext& ctx)
{
    _open_pending(ctx);
    _drop_deleted(ctx);
}

uint32_t MaterialEditor::highlighted_scene_slot() const
{
    return ImGui::GetFrameCount() - _hovered_frame <= 1 ? _hovered_slot : NO_SLOT;
}

MaterialEditor::MeshContext MaterialEditor::_mesh_context(EditorContext& ctx) const
{
    MeshContext out;
    if (viewing_mesh) {
        if (const ParticleDocument* particle = ctx.resource_viewer ? ctx.resource_viewer->particle() : nullptr) {
            out.mesh = particle->guid;
            if (particle->asset.material.valid()) out.materials.push_back(particle->asset.material);
            out.in_viewer = true;
            out.has_slots = false;
            return out;
        }
        const MeshDocument* mesh = ctx.resource_viewer ? ctx.resource_viewer->mesh() : nullptr;
        if (!mesh) return out;
        out.mesh = mesh->guid;
        out.materials = mesh->materials;
        out.materials.resize(std::max<size_t>(out.materials.size(), mesh->mesh_stats.slots));
        out.slot_names = mesh->slot_names;
        out.in_viewer = true;
        return out;
    }
    if (!ctx.scene || !ctx.selection || !ctx.renderer) return out;
    const Entity selected = ctx.selection->primary();
    const MeshInstanceComponent* model = ctx.scene->valid(selected) ? ctx.scene->try_get<MeshInstanceComponent>(selected) : nullptr;
    const MeshSlotCache::Entry* entry = model ? ctx.renderer->resources.mesh_slots.get(model->mesh) : nullptr;
    if (!entry) return out;
    out.mesh = entry->mesh;
    out.materials = entry->materials;
    out.slot_names = entry->slot_names;
    return out;
}

void MaterialEditor::_follow_context(EditorContext& ctx, const MeshContext& p_context)
{
    const bool keep = _keep_open;
    _keep_open = false;
    if (p_context.mesh == _context_mesh) return;
    _context_mesh = p_context.mesh;
    if (keep || !ctx.assets) return;
    const std::vector<Guid>& list = p_context.materials;
    if (document && std::find(list.begin(), list.end(), document->guid) != list.end()) return;
    for (const Guid g : list) {
        const AssetRegistry::Entry* e = ctx.assets->find(g);
        if (!e) continue;
        _pending = g;
        _pending_path = e->path;
        return;
    }
}

static void _open_section(const char* p_label)
{
    ImGui::PushID(p_label);
    ImGui::GetStateStorage()->SetBool(ImGui::GetID("##open"), true);
    ImGui::PopID();
}

void MaterialEditor::draw(EditorContext& ctx)
{
    _drawn_frame = ImGui::GetFrameCount();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) _focused = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByPopup | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const MeshContext context = _mesh_context(ctx);
    _follow_context(ctx, context);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ui_style().panel.padding);
    const bool shown = ImGui::BeginChild("##material_properties", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (shown) {
        if (!_sections_opened) {
            _sections_opened = true;
            _open_section("Materials");
            _open_section("Preview");
        }
        ui_field_push_style();
        if (ui_category("Materials")) _draw_list(ctx, context);
        ui_category_flush();
        ui_field_pop_style();
        if (document) _draw_properties(ctx);
    }
    ImGui::EndChild();
}

void MaterialEditor::_draw_properties(EditorContext& ctx)
{
    ui_field_push_style();
    if (ui_category("Preview")) _draw_preview(ctx);
    ui_category_flush();
    ui_field_pop_style();

    if (Panel* details = document->details()) details->draw_contents(ctx);

    ui_spacing();
    ImGui::BeginDisabled(!dirty());
    const bool revert_clicked = ImGui::Button(ICON_FA_ROTATE_LEFT "  Revert##material", ImVec2(-FLT_MIN, 0.0f));
    ImGui::EndDisabled();
    if (revert_clicked) revert(ctx);
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

std::vector<MaterialEditor::ListRow> MaterialEditor::_rows(EditorContext& ctx, const MeshContext& p_context) const
{
    std::vector<ListRow> rows;
    const std::vector<Guid>& used = p_context.materials;
    const auto is_used = [&](Guid p_guid) { return std::find(used.begin(), used.end(), p_guid) != used.end(); };
    if (viewing_mesh) {
        if (document && !is_used(document->guid)) rows.push_back({ document->guid });
        for (const auto& d : parked) if (d->dirty() && !is_used(d->guid)) rows.push_back({ d->guid });
    }
    const char* search = viewing_mesh ? "" : _search;
    for (size_t i = 0; i < used.size(); i++) {
        if (*search && (!ctx.assets || !ctx.assets->matches(used[i], search))) continue;
        rows.push_back({ used[i], p_context.has_slots ? (uint32_t)i : NO_SLOT });
    }
    if (viewing_mesh || !ctx.assets) return rows;
    for (const Guid g : ctx.assets->list(AssetType::MATERIAL, search)) if (!is_used(g)) rows.push_back({ g });
    return rows;
}

void MaterialEditor::_draw_list(EditorContext& ctx, const MeshContext& p_context)
{
    if (!viewing_mesh) ui_search_bar("##material_search", _search, sizeof(_search), -FLT_MIN);
    const std::vector<ListRow> rows = _rows(ctx, p_context);

    const UiStyle& ui = ui_style();
    const size_t count = rows.size();
    const float row_h = ImGui::GetFontSize() + ui.outliner.row_pad_y * 2.0f;
    const ImVec2 size(ImMax(1.0f, ImGui::GetContentRegionAvail().x), row_h * (float)LIST_ROWS);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui.color.text_field);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui.radius.md);
    const bool shown = ImGui::BeginChild("##material_list", size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (shown && count == 0) {
        ImGui::SetCursorPos(ImVec2(ui.space.lg, ui.space.lg));
        ImGui::PushTextWrapPos(size.x - ui.space.lg);
        ImGui::TextDisabled("%s", viewing_mesh ? "This asset has no materials" : *_search ? "No matches" : "No materials in this project");
        ImGui::PopTextWrapPos();
    } else if (shown) {
        const float width = ImGui::GetCurrentWindow()->InnerRect.GetWidth();
        const Guid active = document ? document->guid : Guid{};
        for (size_t i = 0; i < count; i++) {
            const Guid guid = rows[i].guid;
            const float y = row_h * (float)i;
            const bool reveal = guid == active && _listed != active;
            if (!reveal && (y + row_h < ImGui::GetScrollY() || y > ImGui::GetScrollY() + size.y)) continue;
            ImGui::SetCursorPos(ImVec2(0.0f, y));
            ImGui::PushID((int)i);
            _draw_row(ctx, p_context, guid, rows[i].slot, (i & 1) == 0, width, row_h);
            ImGui::PopID();
            if (reveal) {
                ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY | ImGuiScrollFlags_NoScrollParent);
                _listed = active;
            }
        }
        _listed = active;
        ImGui::SetCursorPos(ImVec2(0.0f, row_h * (float)count));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
}

void MaterialEditor::_draw_row(EditorContext& ctx, const MeshContext& p_context, Guid p_guid, uint32_t p_slot, bool p_striped, float p_width, float p_row_h)
{
    const UiStyle& ui = ui_style();
    const AssetRegistry::Entry* entry = ctx.assets ? ctx.assets->find(p_guid) : nullptr;
    const bool selected = entry && document && document->guid == p_guid;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + ImMax(1.0f, p_width), p0.y + p_row_h);
    if (ImGui::InvisibleButton("##row", ImVec2(p1.x - p0.x, p_row_h)) && entry) open(p_guid, entry->path);
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && p_slot != NO_SLOT) {
        if (p_context.in_viewer) {
            if (MeshDocument* mesh = ctx.resource_viewer->mesh()) mesh->hover_slot(p_slot);
        } else {
            _hovered_slot = p_slot;
            _hovered_frame = ImGui::GetFrameCount();
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (p_striped) dl->AddRectFilled(p0, p1, ui.color.row_alternate);
    if (selected || hovered) dl->AddRectFilled(ImVec2(p0.x + ui.space.xs, p0.y), ImVec2(p1.x - ui.space.xs, p1.y), selected ? ui.color.selection : ui.color.list_hover, ui.radius.md);

    const float font = ImGui::GetFontSize();
    const float icon_w = font * ui.outliner.icon_width_scale;
    const float text_y = ImFloor(p0.y + (p_row_h - font) * 0.5f);
    float x = p0.x + ui.outliner.pad_x + ui.space.xs;
    const VkImageView thumbnail = entry && ctx.thumbnails ? ctx.thumbnails->get(ctx, p_guid, AssetType::MATERIAL) : VK_NULL_HANDLE;
    const VkDescriptorSet image = thumbnail && ctx.imgui ? ctx.imgui->texture_cache.get(thumbnail) : VK_NULL_HANDLE;
    const ImVec2 icon_size = ImGui::CalcTextSize(ICON_FA_PALETTE);
    if (image) {
        const float side = ImFloor(ImMin(p_row_h - 2.0f, icon_w + ui.outliner.icon_gap));
        const ImVec2 a(ImFloor(x + (icon_w - side) * 0.5f), ImFloor(p0.y + (p_row_h - side) * 0.5f));
        dl->AddImage((ImTextureID)image, a, ImVec2(a.x + side, a.y + side));
    } else dl->AddText(ImVec2(ImFloor(x + (icon_w - icon_size.x) * 0.5f), text_y), selected ? ui.color.accent : ui.color.text_dim, ICON_FA_PALETTE);
    x += icon_w + ui.outliner.icon_gap;

    std::string slot;
    if (p_slot != NO_SLOT) {
        const std::string name = mesh_slot_label(p_context.slot_names, p_slot);
        slot = ui_ellipsize(name.c_str(), ImMax(1.0f, (p1.x - x) * SLOT_NAME_SHARE));
        if (hovered) ImGui::SetTooltip("Slot %u: %s", p_slot, name.c_str());
    }
    const float slot_x = ImFloor(p1.x - ui.space.xs - ui.outliner.pad_x - ImGui::CalcTextSize(slot.c_str()).x);
    dl->AddText(ImVec2(slot_x, text_y), ui.color.text_dim, slot.c_str());

    const MaterialDocument* edited = _find(p_guid);
    std::string label = entry ? entry->name : p_guid.valid() ? "Missing material" : "Empty";
    if (entry && edited && edited->dirty()) label += "*";
    const ImU32 color = !entry ? ui.color.text_dim : selected ? ui.color.text_hi : ui.color.text;
    dl->AddText(ImVec2(x, text_y), color, ui_ellipsize(label.c_str(), ImMax(1.0f, slot_x - x - ui.space.sm)).c_str());
}

bool MaterialEditor::_shape_available(EditorContext& ctx, PreviewShape p_shape)
{
    if (preview.has_mesh(p_shape)) return true;
    std::future<MaterialPreviewMesh>& cooking = _cooking[(size_t)p_shape];
    if (!cooking.valid()) cooking = std::async(std::launch::async, preview_shape_load, p_shape);
    if (cooking.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    if (preview.set_mesh(ctx, p_shape, cooking.get()) == Error::OK) return true;
    if (p_shape != PreviewShape::SPHERE) choices[document->guid] = PreviewShape::SPHERE;
    return false;
}

void MaterialEditor::_draw_shapes(ImVec2 p_min, float p_size, PreviewShape& r_shape)
{
    struct Item { const char* icon; const char* tip; };
    static constexpr Item ITEMS[] = {
        { ICON_FA_SQUARE, "Plane" },
        { ICON_FA_CIRCLE, "Sphere" },
        { ICON_FA_CUBE, "Cube" },
        { ICON_FA_BOWLING_BALL, "Shader Ball" },
        { ICON_FA_SHIRT, "Cloth" },
        { ICON_FA_DROPLET, "Fluid" },
    };
    static_assert(std::size(ITEMS) == (size_t)PreviewShape::COUNT);
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < std::size(ITEMS); i++) {
        const ImVec2 a(p_min.x, p_min.y + p_size * (float)i);
        const ImVec2 b(a.x + p_size, a.y + p_size);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID((int)i);
        if (ImGui::InvisibleButton("##shape", ImVec2(p_size, p_size))) r_shape = (PreviewShape)i;
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", ITEMS[i].tip);
        ImGui::PopID();
        const bool on = r_shape == (PreviewShape)i;
        const ImDrawFlags corners = i == 0 ? ImDrawFlags_RoundCornersTop : i + 1 == std::size(ITEMS) ? ImDrawFlags_RoundCornersBottom : ImDrawFlags_RoundCornersNone;
        dl->AddRectFilled(a, ImVec2(b.x, b.y - (i + 1 == std::size(ITEMS) ? 0.0f : 1.0f)), on ? ui.color.selection : hovered ? ui.color.text_field_hover : ui.color.text_field, ui.radius.md, corners);
        ui_text_centered(dl, a, b, on ? ui.color.text_hi : ui.color.text_dim, ITEMS[i].icon);
    }
}

float MaterialEditor::preview_button()
{
    return ImFloor(ImGui::GetFontSize() * PREVIEW_HEIGHT_EMS / (float)PreviewShape::COUNT);
}

void MaterialEditor::_draw_preview(EditorContext& ctx)
{
    if (!ctx.renderer) return;
    const UiStyle& ui = ui_style();
    const float button = preview_button();
    const float height = button * (float)PreviewShape::COUNT;
    const float width = ImFloor(ImGui::GetContentRegionAvail().x - button - ui.space.xs);
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const ImVec2 min(ImFloor(cursor.x), ImFloor(cursor.y));
    const ImVec2 max(min.x + width, min.y + height);

    PreviewShape& choice = choices.try_emplace(document->guid, PreviewShape::SPHERE).first->second;
    _draw_shapes(ImVec2(max.x + ui.space.xs, min.y), button, choice);
    ImGui::SetCursorScreenPos(cursor);
    ImGui::Dummy(ImVec2(ImMax(1.0f, width), height));
    if (width < 2.0f || !ImGui::IsRectVisible(min, max)) return;

    if (!_shape_available(ctx, choice)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(min, max, ui.color.viewport_back, ui.radius.md);
        ui_text_centered(dl, min, max, ui.color.text_dim, "Building shape...");
        return;
    }

    preview.draw(ctx, document->guid, choice, min, max);
}

}
