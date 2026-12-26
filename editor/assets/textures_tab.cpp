#include <editor/assets/textures_tab.h>
#include <core/assets/asset_common.h>
#include <core/assets/texture.h>
#include <core/base/hash.h>
#include <core/base/strings.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/thumbnail_cache.h>
#include <editor/documents/material/material_document.h>
#include <editor/documents/material/material_editor.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <IconsFontAwesome6.h>
#include <imgui_internal.h>
#include <toml++/toml.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace hh {

static void _draw_checker(ImDrawList* p_dl, ImVec2 p_min, ImVec2 p_max)
{
    const float s = TexturesTab::CHECKER_SIZE;
    p_dl->AddRectFilled(p_min, p_max, IM_COL32(58, 58, 58, 255));
    const int columns = (int)std::ceil((p_max.x - p_min.x) / s);
    const int rows = (int)std::ceil((p_max.y - p_min.y) / s);
    for (int y = 0; y < rows; ++y) {
        for (int x = y & 1 ? 0 : 1; x < columns; x += 2) {
            const ImVec2 a(p_min.x + (float)x * s, p_min.y + (float)y * s);
            p_dl->AddRectFilled(a, ImVec2(std::min(a.x + s, p_max.x), std::min(a.y + s, p_max.y)), IM_COL32(84, 84, 84, 255));
        }
    }
}

void TexturesTab::open(EditorContext& ctx, Guid p_guid, const std::filesystem::path& p_path)
{
    _keep_open = true;
    _select(ctx, p_guid, p_path);
}

void TexturesTab::_select(EditorContext& ctx, Guid p_guid, const std::filesystem::path& p_path)
{
    if (guid == p_guid) return;
    _release_views(ctx);
    guid = p_guid;
    path = p_path;
    channels = TextureViewer::CHANNEL_ALL;
    mip = ALL_MIPS;
    _fit_pending = true;
    refresh(ctx);
}

void TexturesTab::refresh(EditorContext& ctx)
{
    source.clear();
    disk_size = 0;
    normal_view = false;
    if (!guid.valid()) return;
    try {
        const toml::table tbl = toml::parse_file(path.string());
        normal_view = tbl[asset_type_section(AssetType::TEXTURE)]["usage"].value_or(std::string()) == texture_usage_name(TextureUsage::NORMAL);
        source = tbl["import"]["source"].value_or(std::string());
    } catch (const toml::parse_error&) {}
    std::error_code ec;
    const uintmax_t bytes = ctx.project ? std::filesystem::file_size(ctx.project->content_path(guid), ec) : 0;
    disk_size = ec ? 0 : (uint64_t)bytes;
}

void TexturesTab::release(EditorContext& ctx)
{
    _release_views(ctx);
    guid = {};
    path.clear();
    _context_key = 0;
    _keep_open = false;
}

void TexturesTab::tick(EditorContext& ctx)
{
    const Texture* texture = _texture(ctx);
    const VkImage image = texture ? texture->image.image : VK_NULL_HANDLE;
    if (image != _image) {
        _release_views(ctx);
        _image = image;
        if (texture && mip >= (int32_t)texture->image.mip_levels) mip = ALL_MIPS;
        _fit_pending = true;
    }
    if (!guid.valid() || !ctx.assets || ctx.assets->dirty) return;
    if (const AssetRegistry::Entry* e = ctx.assets->find(guid)) path = e->path;
    else release(ctx);
}

void TexturesTab::_add(std::vector<Row>& r_rows, Guid p_guid, const char* p_use)
{
    if (!p_guid.valid()) return;
    const auto it = std::find_if(r_rows.begin(), r_rows.end(), [&](const Row& r) { return r.guid == p_guid; });
    if (it == r_rows.end()) {
        r_rows.push_back({ p_guid, p_use });
        return;
    }
    if (it->use.find(p_use) == std::string::npos) it->use += std::string(", ") + p_use;
}

void TexturesTab::_add_material(std::vector<Row>& r_rows, const Material& p_material)
{
    _add(r_rows, p_material.base_color_texture, "Base Color");
    _add(r_rows, p_material.normal_texture, "Normal");
    _add(r_rows, p_material.roughness_texture, "Roughness");
    _add(r_rows, p_material.metallic_texture, "Metallic");
    _add(r_rows, p_material.ao_texture, "AO");
    _add(r_rows, p_material.mask_texture, p_material.alpha_mode == AlphaMode::BLEND ? "Opacity" : "Mask");
    _add(r_rows, p_material.flow_texture, "Flow");
    _add(r_rows, p_material.backlight_texture, "Backlight");
    _add(r_rows, p_material.face_mask_texture, "Face Mask");
    _add(r_rows, p_material.wrinkle_texture, "Wrinkle");
}

std::vector<TexturesTab::Row> TexturesTab::_rows(EditorContext& ctx, uint64_t& r_key) const
{
    std::vector<Row> rows;
    r_key = 0;
    if (!ctx.renderer || !ctx.material_editor) return rows;
    const MaterialEditor& editor = *ctx.material_editor;
    const MaterialEditor::MeshContext context = editor._mesh_context(ctx);
    r_key = context.mesh.value;
    const auto& loaded = ctx.renderer->resources.materials.by_guid;
    for (const Guid g : context.materials) {
        const auto it = loaded.find(g);
        if (it != loaded.end()) _add_material(rows, it->second.material);
    }
    return rows;
}

static void _open_section(const char* p_label)
{
    ImGui::PushID(p_label);
    ImGui::GetStateStorage()->SetBool(ImGui::GetID("##open"), true);
    ImGui::PopID();
}

void TexturesTab::draw(EditorContext& ctx)
{
    uint64_t key = 0;
    std::vector<Row> rows = _rows(ctx, key);
    if (key != _context_key) {
        _context_key = key;
        const bool listed = std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return r.guid == guid; });
        if (!_keep_open && !listed && ctx.assets) {
            for (const Row& r : rows) {
                const AssetRegistry::Entry* e = ctx.assets->find(r.guid);
                if (!e) continue;
                _select(ctx, r.guid, e->path);
                break;
            }
        }
    }
    _keep_open = false;
    const bool scoped = ctx.material_editor && ctx.material_editor->viewing_mesh;
    if (!scoped && ctx.assets) {
        const size_t used = rows.size();
        for (const Guid g : ctx.assets->list(AssetType::TEXTURE, _search)) {
            if (std::none_of(rows.begin(), rows.begin() + (ptrdiff_t)used, [&](const Row& r) { return r.guid == g; })) rows.push_back({ g, {} });
        }
        if (*_search) std::erase_if(rows, [&](const Row& r) { return !ctx.assets->matches(r.guid, _search); });
    }
    if (scoped && guid.valid() && std::none_of(rows.begin(), rows.end(), [&](const Row& r) { return r.guid == guid; })) rows.insert(rows.begin(), Row{ guid, {} });

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ui_style().panel.padding);
    const bool shown = ImGui::BeginChild("##texture_properties", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (shown) {
        if (!_sections_opened) {
            _sections_opened = true;
            _open_section("Textures");
            _open_section("Info");
            _open_section("Preview");
        }
        ui_field_push_style();
        if (ui_category("Textures")) _draw_list(ctx, rows);
        if (guid.valid()) {
            if (ui_category("Info")) _draw_info(ctx);
            if (ui_category("Preview")) _draw_preview(ctx);
        }
        ui_category_flush();
        ui_field_pop_style();
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
}

void TexturesTab::_draw_list(EditorContext& ctx, const std::vector<Row>& p_rows)
{
    const UiStyle& ui = ui_style();
    const bool scoped = ctx.material_editor && ctx.material_editor->viewing_mesh;
    if (!scoped) ui_search_bar("##texture_search", _search, sizeof(_search), -FLT_MIN);
    const float row_h = ImGui::GetFontSize() + ui.outliner.row_pad_y * 2.0f;
    const ImVec2 size(ImMax(1.0f, ImGui::GetContentRegionAvail().x), row_h * (float)LIST_ROWS);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui.color.text_field);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui.radius.md);
    const bool shown = ImGui::BeginChild("##texture_list", size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (shown && p_rows.empty()) {
        ImGui::SetCursorPos(ImVec2(ui.space.lg, ui.space.lg));
        ImGui::PushTextWrapPos(size.x - ui.space.lg);
        ImGui::TextDisabled("%s", scoped ? "This asset has no textures" : *_search ? "No matches" : "No textures in this project");
        ImGui::PopTextWrapPos();
    } else if (shown) {
        const float width = ImGui::GetCurrentWindow()->InnerRect.GetWidth();
        for (size_t i = 0; i < p_rows.size(); i++) {
            const float y = row_h * (float)i;
            const bool reveal = p_rows[i].guid == guid && _listed != guid;
            if (!reveal && (y + row_h < ImGui::GetScrollY() || y > ImGui::GetScrollY() + size.y)) continue;
            ImGui::SetCursorPos(ImVec2(0.0f, y));
            ImGui::PushID((int)i);
            _draw_row(ctx, p_rows[i], (i & 1) == 0, width, row_h);
            ImGui::PopID();
            if (reveal) {
                ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY | ImGuiScrollFlags_NoScrollParent);
                _listed = guid;
            }
        }
        ImGui::SetCursorPos(ImVec2(0.0f, row_h * (float)p_rows.size()));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
}

void TexturesTab::_draw_row(EditorContext& ctx, const Row& p_row, bool p_striped, float p_width, float p_row_h)
{
    const UiStyle& ui = ui_style();
    const AssetRegistry::Entry* entry = ctx.assets ? ctx.assets->find(p_row.guid) : nullptr;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + ImMax(1.0f, p_width), p0.y + p_row_h);
    if (ImGui::InvisibleButton("##row", ImVec2(p1.x - p0.x, p_row_h)) && entry) _select(ctx, p_row.guid, entry->path);
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
        const char* name = entry ? entry->name.c_str() : "Missing texture";
        if (p_row.use.empty()) ImGui::SetTooltip("%s", name);
        else ImGui::SetTooltip("%s\n%s", name, p_row.use.c_str());
    }
    const bool selected = p_row.guid == guid;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (p_striped) dl->AddRectFilled(p0, p1, ui.color.row_alternate);
    if (selected || hovered) dl->AddRectFilled(ImVec2(p0.x + ui.space.xs, p0.y), ImVec2(p1.x - ui.space.xs, p1.y), selected ? ui.color.selection : ui.color.list_hover, ui.radius.md);

    const float font = ImGui::GetFontSize();
    const float icon_w = font * ui.outliner.icon_width_scale;
    const float text_y = ImFloor(p0.y + (p_row_h - font) * 0.5f);
    float x = p0.x + ui.outliner.pad_x + ui.space.xs;
    const VkImageView thumbnail = entry && ctx.thumbnails ? ctx.thumbnails->get(ctx, p_row.guid, AssetType::TEXTURE) : VK_NULL_HANDLE;
    const VkDescriptorSet image = thumbnail && ctx.imgui ? ctx.imgui->texture_cache.get(thumbnail) : VK_NULL_HANDLE;
    if (image) {
        const float side = ImFloor(ImMin(p_row_h - 2.0f, icon_w + ui.outliner.icon_gap));
        const ImVec2 a(ImFloor(x + (icon_w - side) * 0.5f), ImFloor(p0.y + (p_row_h - side) * 0.5f));
        dl->AddImage((ImTextureID)image, a, ImVec2(a.x + side, a.y + side));
    } else dl->AddText(ImVec2(ImFloor(x + (icon_w - ImGui::CalcTextSize(ICON_FA_IMAGE).x) * 0.5f), text_y), selected ? ui.color.accent : ui.color.text_dim, ICON_FA_IMAGE);
    x += icon_w + ui.outliner.icon_gap;

    const std::string use = ui_ellipsize(p_row.use.c_str(), ImMax(1.0f, (p1.x - x) * USE_NAME_SHARE));
    const float use_x = ImFloor(p1.x - ui.space.xs - ui.outliner.pad_x - ImGui::CalcTextSize(use.c_str()).x);
    dl->AddText(ImVec2(use_x, text_y), ui.color.text_dim, use.c_str());
    const ImU32 color = !entry ? ui.color.text_dim : selected ? ui.color.text_hi : ui.color.text;
    dl->AddText(ImVec2(x, text_y), color, ui_ellipsize(entry ? entry->name.c_str() : "Missing texture", ImMax(1.0f, use_x - x - ui.space.sm)).c_str());
}

void TexturesTab::_draw_channels(ImVec2 p_min, float p_size, uint8_t p_available)
{
    static constexpr const char* LABELS[4] = { "R", "G", "B", "A" };
    static constexpr const char* TIPS[4] = { "Red", "Green", "Blue", "Alpha" };
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t bit = (uint8_t)(1u << i);
        const bool enabled = (p_available & bit) != 0;
        const ImVec2 a(p_min.x, p_min.y + p_size * (float)i);
        const ImVec2 b(a.x + p_size, a.y + p_size);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID((int)i);
        if (ImGui::InvisibleButton("##channel", ImVec2(p_size, p_size)) && enabled) channels ^= bit;
        const bool hovered = enabled && ImGui::IsItemHovered();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", enabled ? TIPS[i] : "Not in this texture");
        ImGui::PopID();
        const bool on = enabled && (channels & bit);
        const ImDrawFlags corners = i == 0 ? ImDrawFlags_RoundCornersTop : i == 3 ? ImDrawFlags_RoundCornersBottom : ImDrawFlags_RoundCornersNone;
        dl->AddRectFilled(a, ImVec2(b.x, b.y - (i == 3 ? 0.0f : 1.0f)), on ? ui.color.selection : hovered ? ui.color.text_field_hover : ui.color.text_field, ui.radius.md, corners);
        ui_text_centered(dl, a, b, on ? ui.color.text_hi : ui_with_alpha(ui.color.text_dim, enabled ? 1.0f : 0.35f), LABELS[i]);
    }
}

void TexturesTab::_draw_preview(EditorContext& ctx)
{
    const Texture* texture = _texture(ctx);
    if (!texture || !ctx.texture_viewer || !ctx.imgui || !texture->image.extent.width || !texture->image.extent.height) {
        ImGui::TextDisabled("Not loaded");
        return;
    }
    const UiStyle& ui = ui_style();
    const float button = ImFloor(ImGui::GetFrameHeight());
    const float width = ImFloor(ImGui::GetContentRegionAvail().x - button - ui.space.xs);
    const float aspect = (float)texture->image.extent.height / (float)texture->image.extent.width;
    const float fitted = ImClamp(width * aspect, button * 4.0f, ImMax(ImGui::GetFontSize() * PREVIEW_HEIGHT_EMS, button * 4.0f));
    const float below = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 3.0f + ui.panel_box.body_pad_y;
    const float height = ImFloor(ImMax(fitted, ImGui::GetContentRegionAvail().y - below));
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const ImVec2 min(ImFloor(cursor.x), ImFloor(cursor.y));
    const ImVec2 max(min.x + width, min.y + height);

    _draw_channels(ImVec2(max.x + ui.space.xs, min.y), button, TextureViewer::channel_mask(TextureViewer::channel_count(texture->image.format)));
    if (width >= 2.0f) _draw_canvas(ctx, *texture, min, max);
    ImGui::SetCursorScreenPos(cursor);
    ImGui::Dummy(ImVec2(ImMax(1.0f, width), height));
    _draw_mips(*texture);
}

void TexturesTab::_draw_canvas(EditorContext& ctx, const Texture& p_texture, ImVec2 p_min, ImVec2 p_max)
{
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    const float w = (float)p_texture.image.extent.width;
    const float h = (float)p_texture.image.extent.height;
    const ImVec2 center(p_min.x + size.x * 0.5f, p_min.y + size.y * 0.5f);
    const float fit = std::clamp(std::min(size.x / w, size.y / h), MIN_ZOOM, MAX_ZOOM);

    ImGui::SetCursorScreenPos(p_min);
    ImGui::InvisibleButton("##texture_canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemActive()) {
        pan.x += io.MouseDelta.x;
        pan.y += io.MouseDelta.y;
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    const bool resized = size.x != _fit_size.x || size.y != _fit_size.y;
    const bool was_fit = pan.x == 0.0f && pan.y == 0.0f && zoom == std::clamp(std::min(_fit_size.x / w, _fit_size.y / h), MIN_ZOOM, MAX_ZOOM);
    if (_fit_pending || (resized && was_fit) || (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))) {
        zoom = fit;
        pan = ImVec2(0.0f, 0.0f);
        _fit_pending = false;
    }
    _fit_size = size;
    if (hovered && io.MouseWheel != 0.0f) {
        const float next = std::clamp(zoom * std::pow(ZOOM_STEP, io.MouseWheel), MIN_ZOOM, MAX_ZOOM);
        const ImVec2 rel((io.MousePos.x - center.x - pan.x) / zoom, (io.MousePos.y - center.y - pan.y) / zoom);
        pan.x = io.MousePos.x - center.x - rel.x * next;
        pan.y = io.MousePos.y - center.y - rel.y * next;
        zoom = next;
    }
    pan.x = std::clamp(pan.x, -(w * zoom + size.x) * 0.45f, (w * zoom + size.x) * 0.45f);
    pan.y = std::clamp(pan.y, -(h * zoom + size.y) * 0.45f, (h * zoom + size.y) * 0.45f);

    const ImVec2 p0(std::floor(center.x + pan.x - w * zoom * 0.5f), std::floor(center.y + pan.y - h * zoom * 0.5f));
    const ImVec2 p1(p0.x + w * zoom, p0.y + h * zoom);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p_min, p_max, true);
    _draw_checker(dl, p_min, p_max);
    const TextureViewer& viewer = *ctx.texture_viewer;
    const float texel = zoom * (float)(1u << (uint32_t)std::max(mip, 0));
    const VkSampler sampler = texel >= 1.0f ? viewer.sampler_nearest.sampler : viewer.sampler_linear.sampler;
    const VkImageView view = _view(ctx, p_texture);
    const VkDescriptorSet set = view ? ctx.imgui->texture_cache.get(view, sampler) : VK_NULL_HANDLE;
    if (set) dl->AddImage((ImTextureID)set, p0, p1);
    dl->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f), ui_style().color.line);
    dl->PopClipRect();
}

void TexturesTab::_draw_mips(const Texture& p_texture)
{
    const VkExtent2D full{ p_texture.image.extent.width, p_texture.image.extent.height };
    const auto label = [&](int32_t p_mip, char* r_out, size_t p_size) {
        if (p_mip < 0) std::snprintf(r_out, p_size, "All Mips");
        else std::snprintf(r_out, p_size, "Mip %d  (%u x %u)", p_mip, std::max(full.width >> p_mip, 1u), std::max(full.height >> p_mip, 1u));
    };
    char text[64];
    char percent[16];
    std::snprintf(percent, sizeof(percent), "%.0f%%", zoom * 100.0f);
    label(mip, text, sizeof(text));
    ImGui::SetNextItemWidth(ImMax(1.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("0000%").x - ImGui::GetStyle().ItemSpacing.x));
    if (ImGui::BeginCombo("##mip", text)) {
        for (int32_t i = ALL_MIPS; i < (int32_t)p_texture.image.mip_levels; i++) {
            label(i, text, sizeof(text));
            if (ImGui::Selectable(text, i == mip)) mip = i;
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", percent);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Scroll to zoom, drag to pan, double-click to fit");
}

void TexturesTab::_draw_info(EditorContext& ctx)
{
    ImGui::Text("Name: %s", path.stem().string().c_str());
    if (const Texture* texture = _texture(ctx)) {
        char format[64];
        TextureViewer::format_name(texture->image.format, format, sizeof(format));
        ImGui::Text("Resolution: %u x %u", texture->image.extent.width, texture->image.extent.height);
        ImGui::Text("Format: %s", format);
        ImGui::Text("Mips: %u", texture->image.mip_levels);
        ImGui::Text("Memory: %s", fmt_bytes(texture->image.mem_req.size));
    }
    if (disk_size) ImGui::Text("Disk Size: %s", fmt_bytes(disk_size));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Source: %s", source.empty() ? "None" : source.c_str());
    ImGui::PopTextWrapPos();
}

const Texture* TexturesTab::_texture(EditorContext& ctx) const
{
    return guid.valid() && ctx.renderer ? ctx.renderer->resources.textures.get(guid) : nullptr;
}

VkImageView TexturesTab::_view(EditorContext& ctx, const Texture& p_texture)
{
    if (p_texture.image.image != _image) {
        _release_views(ctx);
        _image = p_texture.image.image;
    }
    uint8_t mask = channels & TextureViewer::channel_mask(TextureViewer::channel_count(p_texture.image.format));
    if (normal_view) mask |= TextureViewer::VIEW_NORMAL;
    for (const View& v : _views) if (v.mask == mask && v.mip == mip) return v.view;
    const VkImageView view = ctx.texture_viewer->create_view(p_texture.image, mip, mask);
    if (view) _views.push_back({ view, mip, mask });
    return view;
}

void TexturesTab::_release_views(EditorContext& ctx)
{
    if (ctx.texture_viewer && ctx.imgui && ctx.renderer) {
        for (const View& v : _views) ctx.texture_viewer->retire(ctx, v.view);
    }
    _views.clear();
    _image = VK_NULL_HANDLE;
}

}
