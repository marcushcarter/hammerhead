#include <editor/assets/content_browser_panel.h>
#include <editor/assets/human_library.h>
#include <editor/ui/toolbar_row.h>
#include <core/assets/particle_program.h>
#include <core/assets/material.h>
#include <core/assets/locomotion.h>
#include <core/base/jobs.h>
#include <core/assets/scene.h>
#include <core/base/strings.h>
#include <core/scene/scene_file.h>
#include <core/scene/scene.h>
#include <core/scene/template.h>
#include <core/base/error.h>
#include <core/io/file_io.h>
#include <core/io/path.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <drivers/windows/dialogs_win32.h>
#include <editor/assets/import/asset_import_tracker.h>
#include <editor/assets/import/import_dialog.h>
#include <editor/assets/import/reimport.h>
#include <editor/assets/references_dialog.h>
#include <editor/assets/thumbnail_cache.h>
#include <editor/assets/asset_field.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/documents/scene/scene_document.h>
#include <editor/documents/document_manager.h>
#include <editor/documents/animation/animation_document.h>
#include <editor/documents/material/material_document.h>
#include <editor/documents/mesh/mesh_document.h>
#include <editor/ui/ui_style.h>
#include <core/assets/particle.h>
#include <editor/documents/human/human_document.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/ui/ui_widgets.h>
#include <drivers/toml/toml_helpers.h>
#include <toml++/toml.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace hh {

struct NewAssetDesc {
    const char* label;
    const char* stem;
    const char* ext;
};

static const NewAssetDesc NEW_ASSETS[] = {
    { "Scene", "New Scene", ".scene" },
    { "Template", "New Template", ".template" },
    { "Material", "New Material", ".material" },
    { "Locomotion Set", "New Locomotion Set", ".locomotion" },
    { "Particle", "New Particle", ".particle" },
    { "Human", "New Human", ".human" },
};
static_assert(std::size(NEW_ASSETS) == (size_t)ContentBrowserPanel::NewAsset::COUNT);

static std::filesystem::path _unique_path(const std::filesystem::path& p_parent, const char* p_stem, const char* p_ext)
{
    std::error_code ec;
    std::filesystem::path path = p_parent / (std::string(p_stem) + p_ext);
    for (int i = 1; std::filesystem::exists(path, ec); ++i) path = p_parent / (std::string(p_stem) + " " + std::to_string(i) + p_ext);
    return path;
}

static bool _duplicable(const std::filesystem::path& p_path)
{
    const std::filesystem::path ext = p_path.extension();
    return ext == ".material" || ext == ".scene" || ext == ".template" || ext == ".locomotion" || ext == ".particle" || ext == ".human";
}

static void _copy_content(const std::filesystem::path& p_from, const std::filesystem::path& p_to, Guid p_guid)
{
    std::error_code ec;
    if (!std::filesystem::exists(p_from, ec)) return;
    std::ifstream in(p_from, std::ios::binary);
    std::vector<uint8_t> bytes;
    if (in) bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (bytes.size() < sizeof(AssetHeader)) {
        log_write("Asset Browser: couldn't read '%s'.", p_from.string().c_str());
        return;
    }
    AssetHeader ah{};
    std::memcpy(&ah, bytes.data(), sizeof(ah));
    ah.guid = p_guid;
    std::memcpy(bytes.data(), &ah, sizeof(ah));
    std::filesystem::create_directories(p_to.parent_path(), ec);
    if (!write_file_atomic(p_to, bytes.data(), bytes.size())) log_write("Asset Browser: couldn't write '%s'.", p_to.string().c_str());
}

static void _duplicate_content(const Project& p_project, const std::filesystem::path& p_from, const std::filesystem::path& p_to)
{
    const AssetInfo from = read_asset_info(p_from);
    const AssetInfo to = read_asset_info(p_to);
    if (!from.valid() || !to.valid() || (from.type != AssetType::SCENE && from.type != AssetType::PARTICLE)) return;
    _copy_content(p_project.content_path(from.guid), p_project.content_path(to.guid), to.guid);
    if (from.type != AssetType::SCENE) return;
    _copy_content(p_project.source_path(from.guid), p_project.source_path(to.guid), to.guid);
}

static std::filesystem::path _duplicate_asset(const std::filesystem::path& p_path)
{
    toml::table tbl;
    try { tbl = toml::parse_file(p_path.string()); }
    catch (const toml::parse_error&) { return {}; }
    toml::table* asset = tbl["asset"].as_table();
    if (!asset) return {};
    asset->insert_or_assign("guid", Guid::generate().to_string());

    const std::string text = toml_text(tbl);
    const std::filesystem::path dst = _unique_path(p_path.parent_path(), p_path.stem().string().c_str(), p_path.extension().string().c_str());
    if (!write_file_atomic(dst, text.data(), text.size())) return {};
    return dst;
}

const char* ContentBrowserPanel::icon_for(const std::filesystem::path& p_path, bool p_is_dir)
{
    if (p_is_dir) return ICON_FA_FOLDER;
    const std::filesystem::path ext = p_path.extension();
    if (ext == ".texture") return ICON_FA_IMAGE;
    if (ext == ".mesh") return MeshDocument::ICON;
    if (ext == ".material") return MaterialDocument::ICON;
    if (ext == ".anim") return AnimationDocument::ICON;
    if (ext == ".scene") return ICON_FA_EARTH_AMERICAS;
    if (ext == ".template") return ICON_FA_BOX;
    if (ext == ".locomotion") return ICON_FA_PERSON_WALKING;
    if (ext == ".particle") return ParticleDocument::ICON;
    if (ext == ".human") return HumanDocument::ICON;
    return ICON_FA_FILE;
}

std::string ContentBrowserPanel::type_name(std::string p_ext)
{
    str_lower(p_ext);
    if (p_ext == ".mesh") return "Mesh";
    if (p_ext == ".texture") return "Texture";
    if (p_ext == ".material") return "Material";
    if (p_ext == ".anim") return "Animation";
    if (p_ext == ".scene") return "Scene";
    if (p_ext == ".template") return "Template";
    if (p_ext == ".locomotion") return "Locomotion Set";
    if (p_ext == ".particle") return "Particle";
    if (p_ext == ".human") return "Human";
    if (!p_ext.empty() && p_ext[0] == '.') p_ext.erase(0, 1);
    for (char& c : p_ext) c = (char)std::toupper((unsigned char)c);
    return p_ext;
}

bool ContentBrowserPanel::open_entry(EditorContext& ctx, const std::filesystem::path& p_path)
{
    const AssetInfo info = read_asset_info(p_path);
    if (!info.valid()) return false;
    switch (info.type) {
        case AssetType::TEXTURE:
        case AssetType::ANIMATION:
        case AssetType::MESH:
        case AssetType::MATERIAL:
        case AssetType::PARTICLE:
        case AssetType::HUMAN:
            if (!ctx.view_asset) return false;
            ctx.view_asset(info.type, info.guid, p_path);
            break;
        case AssetType::TEMPLATE:
            if (!ctx.scene_document) return false;
            ctx.scene_document->open_template(ctx, info.guid, p_path);
            ctx.scene_document->focus_request = true;
            break;
        case AssetType::SCENE:
            if (!ctx.scene_document) return false;
            ctx.scene_document->open(info.guid);
            ctx.scene_document->focus_request = true;
            break;
        default: return false;
    }
    return true;
}

/***************/
/**** CACHE ****/
/***************/

void ContentBrowserPanel::_reset(const std::filesystem::path& p_root)
{
    root = p_root;
    current = p_root;
    dirs.clear();
    open_folders.clear();
    results.clear();
    _result_query.clear();
    _clear_selection();
    rename_target.clear();
    delete_requested = false;
    last_refresh = -1.0e9;
}

void ContentBrowserPanel::_cache_tick(double p_now)
{
    if (!refresh_requested && p_now - last_refresh < CACHE_REFRESH_INTERVAL_S) return;
    dirs.clear();
    last_refresh = p_now;
    refresh_requested = false;
}

ContentBrowserPanel::Dir& ContentBrowserPanel::_cache_get(const std::filesystem::path& p_dir)
{
    auto [it, inserted] = dirs.try_emplace(p_dir);
    if (inserted) _cache_scan(p_dir, it->second);
    return it->second;
}

void ContentBrowserPanel::_cache_scan(const std::filesystem::path& p_dir, Dir& r_dir)
{
    std::error_code ec;
    r_dir.exists = std::filesystem::is_directory(p_dir, ec);
    if (!r_dir.exists) return;
    for (auto it = std::filesystem::directory_iterator(p_dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        Entry e;
        e.path = it->path();
        e.is_dir = it->is_directory(ec);
        e.name = e.path.filename().string();
        e.lower_name = str_lowered(e.name);
        e.icon = icon_for(e.path, e.is_dir);
        if (!e.is_dir) e.info = read_asset_info(e.path);
        r_dir.entries.push_back(std::move(e));
    }
    std::sort(r_dir.entries.begin(), r_dir.entries.end(), [](const Entry& a, const Entry& b) {
        if (a.is_dir != b.is_dir) return a.is_dir;
        return a.lower_name < b.lower_name;
    });
}

void ContentBrowserPanel::_search_collect(const std::filesystem::path& p_dir, const std::string& p_query)
{
    const Dir& dir = _cache_get(p_dir);
    for (const Entry& e : dir.entries) {
        if (results.size() >= MAX_RESULTS) return;
        if (e.lower_name.find(p_query) != std::string::npos) results.push_back(e);
        if (e.is_dir) _search_collect(e.path, p_query);
    }
}

void ContentBrowserPanel::_toggle(const std::filesystem::path& p_dir)
{
    if (!open_folders.erase(p_dir)) open_folders.insert(p_dir);
}

void ContentBrowserPanel::_rows_emit(EditorContext& ctx, const std::filesystem::path& p_dir, uint16_t p_depth, uint64_t p_lines)
{
    const Dir& dir = _cache_get(p_dir);
    size_t total = 0;
    for (const Entry& e : dir.entries) total += e.is_dir ? 1u : 0u;
    size_t i = 0;
    for (const Entry& e : dir.entries) {
        if (!e.is_dir) continue;
        const bool last = ++i == total;
        rows.push_back({ &e, p_depth, last, p_lines });
        if (e.is_dir && open_folders.contains(e.path)) _rows_emit(ctx, e.path, (uint16_t)(p_depth + 1), last || p_depth > 64 ? p_lines : p_lines | (1ull << (p_depth - 1)));
    }
}

/*******************/
/**** SELECTION ****/
/*******************/

bool ContentBrowserPanel::_is_selected(const std::filesystem::path& p_path) const
{
    return std::find(selection.begin(), selection.end(), p_path) != selection.end();
}

void ContentBrowserPanel::_select_only(const std::filesystem::path& p_path)
{
    selection.clear();
    selection.push_back(p_path);
    anchor = p_path;
}

void ContentBrowserPanel::_clear_selection()
{
    selection.clear();
    anchor.clear();
}

void ContentBrowserPanel::_click(const std::vector<std::filesystem::path>& p_order, const std::filesystem::path& p_path, bool p_ctrl, bool p_shift)
{
    const auto at = [&](const std::filesystem::path& p) { return (int)(std::find(p_order.begin(), p_order.end(), p) - p_order.begin()); };
    const int to = at(p_path);
    const int from = p_shift && !anchor.empty() ? at(anchor) : (int)p_order.size();
    if (from < (int)p_order.size() && to < (int)p_order.size()) {
        if (!p_ctrl) selection.clear();
        for (int k = ImMin(from, to); k <= ImMax(from, to); ++k) {
            if (!_is_selected(p_order[k])) selection.push_back(p_order[k]);
        }
        return;
    }
    if (p_ctrl) {
        auto it = std::find(selection.begin(), selection.end(), p_path);
        if (it != selection.end()) selection.erase(it);
        else selection.push_back(p_path);
        anchor = p_path;
        return;
    }
    _select_only(p_path);
}

/**************/
/**** DRAW ****/
/**************/

void ContentBrowserPanel::_drag_source(const Entry& p_entry)
{
    if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) return;
    if (!_is_selected(p_entry.path)) _select_only(p_entry.path);
    if (!ImGui::GetDragDropPayload()) drag_payload = AssetDragPayload::make(p_entry.path);
    ImGui::SetDragDropPayload(AssetDragPayload::TYPE, &drag_payload, sizeof(drag_payload), ImGuiCond_Once);
    if (selection.size() > 1) ImGui::Text("%u items", (uint32_t)selection.size());
    else ImGui::Text("%s  %s", p_entry.icon ? p_entry.icon : "", p_entry.name.c_str());
    ImGui::EndDragDropSource();
}

bool ContentBrowserPanel::_draw_row(EditorContext& ctx, const Entry& p_entry, uint16_t p_depth, float p_row_h, bool p_show_path, uint64_t p_lines, bool p_last)
{
    const UiStyle& ui = ui_style();
    const float font = ImGui::GetFontSize();
    const bool selected = _is_selected(p_entry.path);
    const bool renaming = rename_target == p_entry.path;
    const bool open = p_entry.is_dir && open_folders.contains(p_entry.path);

    ImGui::PushID(p_entry.path.string().c_str());
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p1(p0.x + w, p0.y + p_row_h);
    ImGui::SetNextItemAllowOverlap();
    const bool clicked = ImGui::InvisibleButton("##row", ImVec2(ImMax(1.0f, w), p_row_h));
    const bool hovered = ImGui::IsItemHovered();
    const bool context = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup) && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Right));
    if (context && !selected) _select_only(p_entry.path);
    if (clicked && !renaming) {
        const ImGuiIO& io = ImGui::GetIO();
        _pending_click = { p_entry.path, io.KeyCtrl, io.KeyShift };
        if (p_entry.is_dir && !p_show_path) current = p_entry.path;
    }
    const bool activated = hovered && !renaming && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    if (!p_entry.is_dir && !renaming && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ImGui::GetDragDropPayload()) {
        if (_hover_path != p_entry.path) {
            _hover_path = p_entry.path;
            _hover_info = read_asset_info(p_entry.path);
        }
        if (_hover_info.valid()) asset_tooltip(ctx, _hover_info.guid, _hover_info.type);
    }

    ui_context_menu_push_style();
    if (!renaming && ImGui::BeginPopupContextItem("##row_menu")) {
        _context_menu(ctx, p_entry.path);
        ImGui::EndPopup();
    }
    ui_context_menu_pop_style();
    if (!renaming) _drag_source(p_entry);
    if (p_entry.is_dir) _drop_target(p_entry.path);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool here = p_entry.is_dir && p_entry.path == current;
    if (selected || here || hovered) dl->AddRectFilled(ImVec2(p0.x + ui.space.xs, p0.y), ImVec2(p1.x - ui.space.xs, p1.y), selected || here ? ui.color.selection : ui.color.list_hover, ui.radius.md);

    const float text_y = ImFloor(p0.y + (p_row_h - font) * 0.5f);
    float x = p0.x + ui.outliner.pad_x + (float)p_depth * font;
    const bool has_box = p_entry.is_dir && !p_show_path;
    (void)p_lines;
    (void)p_last;
    if (has_box) {
        ImGui::SetCursorScreenPos(ImVec2(x, p0.y));
        if (ImGui::InvisibleButton("##arrow", ImVec2(font, p_row_h))) _toggle(p_entry.path);
        ui_chevron(dl, ImVec2(ImFloor(x + font * 0.5f) + 0.5f, ImFloor(p0.y + p_row_h * 0.5f) + 0.5f), ImFloor(font * 0.45f), open ? ImGuiDir_Down : ImGuiDir_Right, ImGui::IsItemHovered() ? ui.color.text_hi : ui.color.text_dim, ui.stroke.thin);
    }
    if (!p_show_path) x += font + ui.outliner.box_gap;

    const float icon_w = font * ui.outliner.icon_width_scale;
    const float icon_px = ImFloor(font * 1.2f);
    const ImVec2 icon_at(x + ImFloor((icon_w - icon_px) * 0.5f), p0.y + ImFloor((p_row_h - icon_px) * 0.5f));
    if (p_entry.is_dir) ui_icon_folder(dl, icon_at, icon_px);
    else ui_icon_file(dl, icon_at, icon_px);
    x += icon_w + ui.outliner.icon_gap;

    if (renaming) {
        const UiRename rename = ui_inline_rename(ImVec2(x, p0.y), ImMax(1.0f, p1.x - x - ui.space.sm), rename_buf, sizeof(rename_buf), rename_focus);
        if (rename != UiRename::NONE) {
            if (rename == UiRename::COMMIT) _rename_commit();
            rename_target.clear();
        }
    } else {
        dl->PushClipRect(ImVec2(x, p0.y), p1, true);
        if (p_show_path) {
            const std::string rel = p_entry.path.lexically_relative(root).generic_string();
            dl->AddText(ImVec2(x, text_y), ui.color.text, rel.c_str());
            const size_t name_at = rel.size() >= p_entry.name.size() ? rel.size() - p_entry.name.size() : 0;
            const size_t n = _result_query.size();
            if (n > 0) {
                for (size_t at = p_entry.lower_name.find(_result_query); at != std::string::npos; at = p_entry.lower_name.find(_result_query, at + n)) {
                    const char* s0 = rel.c_str() + name_at + at;
                    ImFont* f = ImGui::GetFont();
                    const float hx0 = x + f->CalcTextSizeA(font, FLT_MAX, 0.0f, rel.c_str(), s0).x;
                    const float hx1 = x + f->CalcTextSizeA(font, FLT_MAX, 0.0f, rel.c_str(), s0 + n).x;
                    dl->AddRectFilled(ImVec2(hx0, p0.y + 1.0f), ImVec2(hx1, p1.y - 1.0f), ui.color.search_match);
                    dl->AddText(ImVec2(hx0, text_y), IM_COL32(0, 0, 0, 255), s0, s0 + n);
                }
            }
        } else {
            dl->AddText(ImVec2(x, text_y), ui.color.text, p_entry.name.c_str());
        }
        dl->PopClipRect();
    }

    if (_scroll_target == p_entry.path) {
        ImGui::SetScrollHereY(0.5f);
        _scroll_target.clear();
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::PopID();
    return activated;
}

float ContentBrowserPanel::_draw_import_bar(EditorContext& ctx, ImVec2 p_origin)
{
    std::filesystem::path first;
    uint32_t count = 0;
    const float progress = ctx.imports ? ctx.imports->overall(first, count) : 0.0f;
    if (count == 0) return 0.0f;
    const UiStyle& ui = ui_style();
    const float h = ui.row;
    const float x0 = ImGui::GetWindowPos().x;
    const float x1 = x0 + ImGui::GetWindowSize().x;
    const ImVec2 p0(x0, p_origin.y);
    const ImVec2 p1(x1, p_origin.y + h);
    ImGui::SetCursorScreenPos(p0);
    ImGui::InvisibleButton("##import_bar", ImVec2(ImMax(1.0f, x1 - x0), h));
    ui_context_menu_push_style();
    if (ImGui::BeginPopupContextItem("##import_bar_menu")) {
        if (ImGui::MenuItem(count > 1 ? "Cancel All Imports" : "Cancel Import")) ctx.imports->cancel_all();
        ImGui::EndPopup();
    }
    ui_context_menu_pop_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p0, p1, false);
    dl->AddRectFilled(p0, p1, ui.color.field);
    dl->AddRectFilled(p0, ImVec2(x0 + (x1 - x0) * progress, p1.y), ui.color.accent);
    char label[320];
    if (count > 1) std::snprintf(label, sizeof(label), "Importing %u assets  %d%%", count, (int)(progress * 100.0f));
    else std::snprintf(label, sizeof(label), "Importing %s  %d%%", first.filename().string().c_str(), (int)(progress * 100.0f));
    ui_text_centered(dl, p0, p1, ui.color.text, label, nullptr);
    dl->PopClipRect();
    return h;
}

void ContentBrowserPanel::_draw_root(float p_row_h)
{
    const UiStyle& ui = ui_style();
    const float font = ImGui::GetFontSize();
    ImGui::PushID("##asset_root");
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const ImVec2 p1(p0.x + w, p0.y + p_row_h);
    ImGui::SetNextItemAllowOverlap();
    if (ImGui::InvisibleButton("##row", ImVec2(ImMax(1.0f, w), p_row_h))) {
        _clear_selection();
        current = root;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) root_open = !root_open;
    }
    const bool hovered = ImGui::IsItemHovered();
    _drop_target(root);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered || current == root) dl->AddRectFilled(ImVec2(p0.x + ui.space.xs, p0.y), ImVec2(p1.x - ui.space.xs, p1.y), current == root ? ui.color.selection : ui.color.list_hover, ui.radius.md);
    const float x = p0.x + ui.outliner.pad_x;
    ImGui::SetCursorScreenPos(ImVec2(x, p0.y));
    if (ImGui::InvisibleButton("##arrow", ImVec2(font, p_row_h))) root_open = !root_open;
    ui_chevron(dl, ImVec2(ImFloor(x + font * 0.5f) + 0.5f, ImFloor(p0.y + p_row_h * 0.5f) + 0.5f), ImFloor(font * 0.45f), root_open ? ImGuiDir_Down : ImGuiDir_Right, ImGui::IsItemHovered() ? ui.color.text_hi : ui.color.text_dim, ui.stroke.thin);
    const float icon_w = font * ui.outliner.icon_width_scale;
    const float icon_px = ImFloor(font * 1.2f);
    ui_icon_folder(dl, ImVec2(x + font + ui.outliner.box_gap + ImFloor((icon_w - icon_px) * 0.5f), p0.y + ImFloor((p_row_h - icon_px) * 0.5f)), icon_px);
    const std::string name = root.filename().string();
    dl->AddText(ImVec2(x + font + ui.outliner.box_gap + icon_w + ui.outliner.icon_gap, ImFloor(p0.y + (p_row_h - font) * 0.5f)), ui.color.text, name.c_str());
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::PopID();
}

void ContentBrowserPanel::_list_end(EditorContext& ctx)
{
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered() && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift) _clear_selection();
    ui_context_menu_push_style();
    if (ImGui::BeginPopupContextWindow("##browser_empty", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        _common_assets_menu(ctx);
        ImGui::EndPopup();
    }
    ui_context_menu_pop_style();
}

static void _row_stripe(int p_index, float p_row_h)
{
    if ((p_index & 1) != 0) return;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y + p_row_h), ui_style().color.row_alternate);
}

void ContentBrowserPanel::_draw_list(EditorContext& ctx, const char* p_id, ImVec2 p_size, bool p_results)
{
    const UiStyle& ui = ui_style();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui.color.outliner_back);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    const bool visible = ImGui::BeginChild(p_id, p_size, ImGuiChildFlags_None);
    ImGui::PopStyleColor();
    if (visible) {
        const float row_h = ImGui::GetFontSize() + ui.outliner.row_pad_y * 2.0f;
        std::filesystem::path activate;
        if (p_results) {
            ImGuiListClipper clipper;
            clipper.Begin((int)results.size(), row_h);
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    _row_stripe(i, row_h);
                    if (_draw_row(ctx, results[i], 0, row_h, true)) activate = results[i].path;
                }
            }
        } else {
            rows.clear();
            _row_stripe(0, row_h);
            _draw_root(row_h);
            if (root_open) _rows_emit(ctx, root, 1, 0);
            ImGuiListClipper clipper;
            clipper.Begin((int)rows.size(), row_h);
            if (!_scroll_target.empty()) {
                for (int i = 0; i < (int)rows.size(); i++) {
                    if (rows[i].entry->path == _scroll_target) clipper.IncludeItemByIndex(i);
                }
            }
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const Row& r = rows[i];
                    _row_stripe(i + 1, row_h);
                    if (_draw_row(ctx, *r.entry, r.depth, row_h, false, r.lines, r.last)) activate = r.entry->path;
                }
            }
        }
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        if (!_pending_click.path.empty()) {
            std::vector<std::filesystem::path> order;
            if (p_results) {
                order.reserve(results.size());
                for (const Entry& e : results) order.push_back(e.path);
            } else {
                order.reserve(rows.size());
                for (const Row& r : rows) order.push_back(r.entry->path);
            }
            const PendingClick click = std::move(_pending_click);
            _pending_click = {};
            _click(order, click.path, click.ctrl, click.shift);
        }
        if (!p_results) {
            const ImRect area = ImGui::GetCurrentWindow()->Rect();
            if (ImGui::BeginDragDropTargetCustom(area, ImGui::GetID("##root_drop"))) {
                _drop_accept(root);
                ImGui::EndDragDropTarget();
            }
        }
        _list_end(ctx);
        if (!activate.empty()) {
            std::error_code ec;
            if (std::filesystem::is_directory(activate, ec)) {
                if (p_results) {
                    for (std::filesystem::path p = activate; !p.empty() && p != root && p.has_parent_path(); p = p.parent_path()) open_folders.insert(p);
                    _select_only(activate);
                    _scroll_target = activate;
                } else {
                    _toggle(activate);
                }
            } else {
                open_entry(ctx, activate);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void ContentBrowserPanel::_draw_grid(EditorContext& ctx, ImVec2 p_size, const std::vector<const Entry*>& p_items)
{
    const UiStyle& ui = ui_style();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui.space.md, ui.space.md));
    const bool visible = ImGui::BeginChild("##grid", p_size, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (visible) {
        const float font = ImGui::GetFontSize();
        const float gap = ui.space.sm;
        const float card_w = ImFloor(font * 5.5f);
        const float card_h = card_w + font + ui.space.xs;
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const int cols = ImMax(1, (int)((avail_w + gap) / (card_w + gap)));
        const int row_count = ((int)p_items.size() + cols - 1) / cols;
        const float step = card_h + gap;
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        std::filesystem::path activate;

        ImGuiListClipper clipper;
        clipper.Begin(row_count, step);
        if (!_scroll_target.empty()) {
            for (int i = 0; i < (int)p_items.size(); i++) {
                if (p_items[i]->path == _scroll_target) clipper.IncludeItemByIndex(i / cols);
            }
        }
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
                const float y = origin.y + (float)r * step;
                for (int c = 0; c < cols; c++) {
                    const int i = r * cols + c;
                    if (i >= (int)p_items.size()) break;
                    if (_draw_card(ctx, *p_items[i], ImVec2(origin.x + (float)c * (card_w + gap), y), card_w, card_h)) activate = p_items[i]->path;
                }
                ImGui::SetCursorScreenPos(ImVec2(origin.x, y + step));
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + (float)row_count * step));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));

        if (!_pending_click.path.empty()) {
            std::vector<std::filesystem::path> order;
            order.reserve(p_items.size());
            for (const Entry* e : p_items) order.push_back(e->path);
            const PendingClick click = std::move(_pending_click);
            _pending_click = {};
            _click(order, click.path, click.ctrl, click.shift);
        }
        const ImRect area = ImGui::GetCurrentWindow()->Rect();
        if (ImGui::BeginDragDropTargetCustom(area, ImGui::GetID("##grid_drop"))) {
            _drop_accept(current);
            ImGui::EndDragDropTarget();
        }
        _list_end(ctx);
        if (!activate.empty()) {
            std::error_code ec;
            if (std::filesystem::is_directory(activate, ec)) {
                for (std::filesystem::path p = activate; !p.empty() && p != root && p.has_parent_path(); p = p.parent_path()) open_folders.insert(p);
                current = activate;
                search_buf[0] = '\0';
                _clear_selection();
            } else {
                open_entry(ctx, activate);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

bool ContentBrowserPanel::_draw_card(EditorContext& ctx, const Entry& p_entry, ImVec2 p_pos, float p_w, float p_h)
{
    const UiStyle& ui = ui_style();
    const float font = ImGui::GetFontSize();
    const bool selected = _is_selected(p_entry.path);
    const bool renaming = rename_target == p_entry.path;

    ImGui::PushID(p_entry.path.string().c_str());
    ImGui::SetCursorScreenPos(p_pos);
    ImGui::SetNextItemAllowOverlap();
    const bool clicked = ImGui::InvisibleButton("##card", ImVec2(p_w, p_h));
    const bool hovered = ImGui::IsItemHovered();
    const bool context = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup) && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Right));
    if (context && !selected) _select_only(p_entry.path);
    if (clicked && !renaming) {
        const ImGuiIO& io = ImGui::GetIO();
        _pending_click = { p_entry.path, io.KeyCtrl, io.KeyShift };
    }
    const bool activated = hovered && !renaming && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    if (!p_entry.is_dir && !renaming && p_entry.info.valid() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ImGui::GetDragDropPayload()) asset_tooltip(ctx, p_entry.info.guid, p_entry.info.type);

    ui_context_menu_push_style();
    if (!renaming && ImGui::BeginPopupContextItem("##row_menu")) {
        _context_menu(ctx, p_entry.path);
        ImGui::EndPopup();
    }
    ui_context_menu_pop_style();
    if (!renaming) _drag_source(p_entry);
    if (p_entry.is_dir) _drop_target(p_entry.path);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b(p_pos.x + p_w, p_pos.y + p_h);
    dl->AddRectFilled(p_pos, b, selected ? ui.color.selection : hovered ? ui.color.list_hover : ui.color.panel_sub, ui.radius.lg);
    if (selected) dl->AddRect(p_pos, b, ui.color.accent, ui.radius.lg);

    const float pad = ui.space.xs;
    const float side = p_w - pad * 2.0f;
    const ImVec2 ta(p_pos.x + pad, p_pos.y + pad);
    const ImVec2 tb(ta.x + side, ta.y + side - font * 0.5f);
    const ImVec2 center(ImFloor((ta.x + tb.x) * 0.5f), ImFloor((ta.y + tb.y) * 0.5f));
    dl->AddRectFilled(ta, tb, ui.color.field, ui.radius.md);
    if (p_entry.is_dir) {
        const float px = ImFloor((tb.y - ta.y) * 0.6f);
        ui_icon_folder(dl, ImVec2(center.x - ImFloor(px * 0.5f), center.y - ImFloor(px * 0.5f)), px);
    } else {
        const VkImageView view = p_entry.info.valid() && ctx.thumbnails ? ctx.thumbnails->get(ctx, p_entry.info.guid, p_entry.info.type) : VK_NULL_HANDLE;
        const VkDescriptorSet set = view && ctx.imgui ? ctx.imgui->texture_cache.get(view) : VK_NULL_HANDLE;
        if (set) {
            const float w = tb.y - ta.y;
            const ImVec2 ia(center.x - ImFloor(w * 0.5f), ta.y);
            dl->AddImageRounded((ImTextureID)set, ia, ImVec2(ia.x + w, tb.y), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, ui.radius.md);
        } else {
            const char* icon = p_entry.icon ? p_entry.icon : ICON_FA_FILE;
            const float size = ImFloor((tb.y - ta.y) * 0.45f);
            const ImVec2 is = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, icon);
            dl->AddText(ImGui::GetFont(), size, ImVec2(ImFloor(center.x - is.x * 0.5f), ImFloor(center.y - is.y * 0.5f)), p_entry.info.valid() ? asset_type_color(p_entry.info.type) : ui.color.text_dim, icon);
        }
        if (p_entry.info.valid()) dl->AddRectFilled(ImVec2(ta.x, tb.y - 2.0f), tb, asset_type_color(p_entry.info.type), ui.radius.md, ImDrawFlags_RoundCornersBottom);
    }

    const float ly = tb.y + ImFloor((b.y - tb.y - font) * 0.5f);
    if (renaming) {
        const UiRename rename = ui_inline_rename(ImVec2(p_pos.x + pad, ly), side, rename_buf, sizeof(rename_buf), rename_focus);
        if (rename != UiRename::NONE) {
            if (rename == UiRename::COMMIT) _rename_commit();
            rename_target.clear();
        }
    } else {
        const std::string label = p_entry.is_dir ? p_entry.name : p_entry.path.stem().string();
        const std::string fit = ui_ellipsize(label.c_str(), side);
        const float tw = ImGui::CalcTextSize(fit.c_str()).x;
        dl->AddText(ImVec2(ImFloor(p_pos.x + (p_w - tw) * 0.5f), ly), selected ? ui.color.text_hi : ui.color.text, fit.c_str());
    }

    if (_scroll_target == p_entry.path) {
        ImGui::SetCursorScreenPos(p_pos);
        ImGui::SetScrollHereY(0.5f);
        _scroll_target.clear();
    }
    ImGui::PopID();
    return activated;
}

void ContentBrowserPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    r_row.search("##asset_search", search_buf, sizeof(search_buf), r_row.remaining() - r_row.icon_width() - ui_style().header.item_gap);
    if (r_row.icon("##asset_new", ICON_FA_PLUS, "New asset or folder")) ImGui::OpenPopup("##asset_new_menu");
    ui_context_menu_push_style();
    if (ImGui::BeginPopup("##asset_new_menu")) {
        _common_assets_menu(ctx);
        ImGui::EndPopup();
    }
    ui_context_menu_pop_style();
}

void ContentBrowserPanel::draw_contents(EditorContext& ctx)
{
    registry = ctx.assets;
    if (root != ctx.project->assets_dir) _reset(ctx.project->assets_dir);
    _cache_tick(ImGui::GetTime());

    const ImVec2 top = ImGui::GetCursorScreenPos();
    const float bar_h = _draw_import_bar(ctx, top);
    const ImVec2 origin(top.x, top.y + bar_h);
    const float list_y = origin.y;
    const ImVec2 avail(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x - origin.x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y - list_y);
    const std::string query = str_lowered(search_buf);
    ImGui::SetCursorScreenPos(ImVec2(origin.x, list_y));

    if (current.empty() || !_cache_get(current).exists) current = root;
    const float tree_w = ImMin(ImFloor(avail.x * 0.3f), ImFloor(ImGui::GetFontSize() * 14.0f));
    _draw_list(ctx, "##tree", ImVec2(tree_w, ImMax(1.0f, avail.y)), false);
    std::vector<const Entry*> items;
    if (query.empty()) {
        results.clear();
        _result_query.clear();
        for (const Entry& e : _cache_get(current).entries) items.push_back(&e);
    } else {
        if (query != _result_query || _result_time != last_refresh) {
            _result_query = query;
            _result_time = last_refresh;
            results.clear();
            _search_collect(root, query);
        }
        for (const Entry& e : results) items.push_back(&e);
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x + tree_w, list_y));
    _draw_grid(ctx, ImVec2(ImMax(1.0f, avail.x - tree_w), ImMax(1.0f, avail.y)), items);

    if (delete_requested) {
        delete_requested = false;
        _delete_now(ctx);
    }
    if (_delete_refresh && _deleting->load() == 0u) {
        _delete_refresh = false;
        request_refresh();
    }
}

/*****************/
/**** EDITING ****/
/*****************/

std::filesystem::path ContentBrowserPanel::_target_folder() const
{
    if (selection.empty()) return current.empty() ? root : current;
    std::error_code ec;
    const std::filesystem::path& last = selection.back();
    return std::filesystem::is_directory(last, ec) ? last : last.parent_path();
}

bool ContentBrowserPanel::_nested_in_selection(const std::filesystem::path& p_path) const
{
    for (const std::filesystem::path& o : selection) {
        if (o != p_path && Paths::is_under(p_path, o)) return true;
    }
    return false;
}

void ContentBrowserPanel::_begin_new(const std::filesystem::path& p_path)
{
    for (std::filesystem::path p = p_path.parent_path(); !p.empty() && p != root && p.has_parent_path(); p = p.parent_path()) open_folders.insert(p);
    _select_only(p_path);
    _rename_begin(p_path);
    _scroll_target = p_path;
    request_refresh();
}

void ContentBrowserPanel::_rename_begin(const std::filesystem::path& p_path)
{
    rename_target = p_path;
    std::error_code ec;
    std::snprintf(rename_buf, sizeof(rename_buf), "%s", std::filesystem::is_directory(p_path, ec) ? p_path.filename().string().c_str() : p_path.stem().string().c_str());
    rename_focus = true;
}

void ContentBrowserPanel::_rename_commit()
{
    if (rename_buf[0] == '\0' || rename_target.empty()) return;
    std::filesystem::path dst = rename_target;
    dst.replace_filename(std::string(rename_buf) + rename_target.extension().string());
    Paths::rename(rename_target, rename_buf);
    for (std::filesystem::path& p : selection) if (p == rename_target) p = dst;
    if (anchor == rename_target) anchor = dst;
    request_refresh();
}

void ContentBrowserPanel::_new_folder(EditorContext& ctx)
{
    (void)ctx;
    std::error_code ec;
    const std::filesystem::path path = _unique_path(_target_folder(), "New Folder", "");
    if (!std::filesystem::create_directory(path, ec)) return;
    _begin_new(path);
}

void ContentBrowserPanel::_duplicate_selection(EditorContext& ctx)
{
    std::vector<std::filesystem::path> created;
    for (const std::filesystem::path& p : selection) {
        if (!_duplicable(p)) continue;
        const std::filesystem::path dst = _duplicate_asset(p);
        if (dst.empty()) {
            log_write("Asset Browser: failed to duplicate '%s'.", p.string().c_str());
            continue;
        }
        if (ctx.renderer && dst.extension() == ".material") ctx.renderer->resources.materials.load(dst);
        if (ctx.project) _duplicate_content(*ctx.project, p, dst);
        if (ctx.project && ctx.renderer && dst.extension() == ParticleAsset::EXTENSION) {
            const Guid guid = read_asset_info(dst).guid;
            ctx.renderer->resources.particle_programs.load(guid, ctx.project->content_path(guid));
        }
        created.push_back(dst);
    }
    if (created.empty()) return;
    if (created.size() == 1) {
        _begin_new(created.front());
        return;
    }
    selection = created;
    anchor = created.back();
    request_refresh();
}

void ContentBrowserPanel::_import(EditorContext& ctx)
{
    const std::filesystem::path folder = _target_folder();
    std::error_code ec;
    if (!std::filesystem::exists(folder, ec)) return;
    std::vector<std::wstring> files = drivers::Win32Dialogs::open_files(
        L"All Supported\0*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.fbx;*.gltf;*.glb;*.obj;*.dae;*.stl;*.ply;*.3ds;*.blend\0"
        L"Models\0*.fbx;*.gltf;*.glb;*.obj;*.dae;*.stl;*.ply;*.3ds;*.blend\0"
        L"Images\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0"
        L"All Files\0*.*\0"
    );
    for (const std::wstring& f : files) {
        const std::filesystem::path source = f;
        if (!ctx.import_dialog->push(ctx, source, folder)) log_write("Skipped unsupported import: %s", source.string().c_str());
    }
    if (!files.empty() && folder != root) open_folders.insert(folder);
}

void ContentBrowserPanel::_move_selection(const std::filesystem::path& p_dst)
{
    for (const std::filesystem::path& p : selection) {
        if (_nested_in_selection(p) || p == p_dst || Paths::is_under(p_dst, p)) continue;
        Paths::move(p, p_dst);
    }
    _clear_selection();
    request_refresh();
}

void ContentBrowserPanel::_drop_target(const std::filesystem::path& p_dst)
{
    if (!ImGui::BeginDragDropTarget()) return;
    _drop_accept(p_dst);
    ImGui::EndDragDropTarget();
}

void ContentBrowserPanel::_drop_accept(const std::filesystem::path& p_dst)
{
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(AssetDragPayload::TYPE)) {
        const AssetDragPayload* asset = (const AssetDragPayload*)payload->Data;
        if (asset->path[0]) {
            if (_is_selected(asset->path)) _move_selection(p_dst);
            else Paths::move(asset->path, p_dst);
        }
        request_refresh();
    }
}

void ContentBrowserPanel::_delete_content(EditorContext& ctx, const std::filesystem::path& p_asset, std::vector<std::filesystem::path>& r_files)
{
    AssetInfo info = read_asset_info(p_asset);
    if (!info.valid()) return;
    if (ctx.renderer) {
        switch (info.type) {
            case AssetType::TEXTURE: ctx.renderer->resources.textures.unload(info.guid); break;
            case AssetType::HUMAN: HumanLibrary::unload(ctx.renderer->resources, info.guid); break;
            case AssetType::MESH: ctx.renderer->resources.geometry.unload(info.guid); ctx.renderer->resources.skeletons.unload(info.guid); ctx.renderer->resources.mesh_slots.unload(info.guid); break;
            case AssetType::MATERIAL: ctx.renderer->resources.materials.unload(info.guid); break;
            case AssetType::PARTICLE: ctx.renderer->resources.particle_programs.unload(info.guid); break;
            default: break;
        }
    }
    r_files.push_back(ctx.project->content_path(info.guid));
    if (info.type == AssetType::SCENE) {
        r_files.push_back(ctx.project->source_path(info.guid));
        r_files.push_back(ctx.project->content_path(info.guid, SceneFile::EXTENSION));
    }
}

void ContentBrowserPanel::_delete_files(std::vector<std::filesystem::path> p_files)
{
    if (p_files.empty()) return;
    _deleting->fetch_add(1u);
    _delete_refresh = true;
    job_system().run_background_owned([files = std::move(p_files), counter = _deleting]() {
        for (const std::filesystem::path& f : files) {
            Paths::remove_to_recycle(f);
            std::error_code ec;
            const std::filesystem::path parent = f.parent_path();
            if (f.extension() == ".bin" && std::filesystem::is_directory(parent, ec) && std::filesystem::is_empty(parent, ec) && !ec) std::filesystem::remove(parent, ec);
        }
        counter->fetch_sub(1u);
    }, nullptr, "Delete Assets");
}

void ContentBrowserPanel::_delete_asset(EditorContext& ctx, const std::filesystem::path& p_path)
{
    std::vector<std::filesystem::path> files;
    _delete_content(ctx, p_path, files);
    files.push_back(p_path);
    _delete_files(std::move(files));
}

void ContentBrowserPanel::_delete_folder(EditorContext& ctx, const std::filesystem::path& p_folder)
{
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (auto it = std::filesystem::recursive_directory_iterator(p_folder, ec); it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_directory(ec)) continue;
        const std::filesystem::path ext = it->path().extension();
        if (ext == ".texture" || ext == ".mesh" || ext == ".material" || ext == ".anim" || ext == ".particle" || ext == HumanAsset::EXTENSION || ext == SceneFile::EXTENSION) _delete_content(ctx, it->path(), files);
    }
    files.push_back(p_folder);
    _delete_files(std::move(files));
}

void ContentBrowserPanel::_delete_folders_only()
{
    std::error_code ec;
    for (const std::filesystem::path& p : selection) {
        if (!std::filesystem::is_directory(p, ec)) continue;
        std::vector<std::filesystem::path> children;
        for (auto it = std::filesystem::directory_iterator(p, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) children.push_back(it->path());
        for (const std::filesystem::path& child : children) Paths::move(child, p.parent_path());
        if (std::filesystem::is_empty(p, ec)) Paths::remove_to_recycle(p);
        else log_write("Asset Browser: '%s' kept, some items already exist in the parent folder.", p.string().c_str());
    }
    _clear_selection();
    request_refresh();
}

void ContentBrowserPanel::_delete_selection()
{
    uint32_t folders = 0;
    uint32_t contents = 0;
    const std::filesystem::path* first = nullptr;
    std::error_code ec;
    for (const std::filesystem::path& p : selection) {
        if (!std::filesystem::is_directory(p, ec) || _nested_in_selection(p)) continue;
        uint32_t count = 0;
        for (auto it = std::filesystem::recursive_directory_iterator(p, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) count++;
        if (count == 0) continue;
        contents += count;
        if (!first) first = &p;
        folders++;
    }
    if (folders == 0) {
        delete_requested = true;
        return;
    }
    const std::wstring heading = folders == 1 ? L"Delete \"" + first->filename().wstring() + L"\" with " + std::to_wstring(contents) + L" items?" : L"Delete " + std::to_wstring(folders) + L" folders with " + std::to_wstring(contents) + L" items?";
    if (drivers::Win32Dialogs::confirm(folders == 1 ? L"Delete Folder" : L"Delete Folders", heading.c_str(), L"Deleted files go to the Recycle Bin.")) delete_requested = true;
}

void ContentBrowserPanel::_delete_now(EditorContext& ctx)
{
    std::error_code ec;
    for (const std::filesystem::path& p : selection) {
        if (_nested_in_selection(p) || !std::filesystem::exists(p, ec)) continue;
        if (std::filesystem::is_directory(p, ec)) _delete_folder(ctx, p);
        else _delete_asset(ctx, p);
    }
    _clear_selection();
    request_refresh();
}

void ContentBrowserPanel::_context_menu(EditorContext& ctx, const std::filesystem::path& p_row)
{
    std::error_code ec;
    const uint32_t count = (uint32_t)selection.size();
    bool any_folder = false;
    for (const std::filesystem::path& p : selection) any_folder = any_folder || std::filesystem::is_directory(p, ec);

    if (!any_folder && count == 1 && ImGui::MenuItem("Open")) open_entry(ctx, p_row);
    if (ImGui::MenuItem("Rename")) _rename_begin(p_row);
    if (_duplicable(p_row) && ImGui::MenuItem("Duplicate")) _duplicate_selection(ctx);
    if (!any_folder) {
        const bool reimportable = std::any_of(selection.begin(), selection.end(), [](const std::filesystem::path& p) { return can_reimport(p); });
        if (reimportable) {
            ImGui::Separator();
            const bool has_settings = std::any_of(selection.begin(), selection.end(), [](const std::filesystem::path& p) { return reimport_has_settings(reimport_target(p).kind); });
            if (ImGui::MenuItem("Reimport")) reimport_assets(ctx, selection);
            if (ImGui::MenuItem("Reimport With Settings...", nullptr, false, has_settings)) reimport_with_settings(ctx, selection);
        }
    }
    const AssetInfo info = count == 1 && !any_folder ? read_asset_info(p_row) : AssetInfo{};
    if (info.valid() && ctx.references_dialog) {
        ImGui::Separator();
        if (ImGui::MenuItem("Find References")) ctx.references_dialog->open(ctx, info.guid, ReferencesDialog::Mode::FIND);
        if (ImGui::MenuItem("Replace References...")) ctx.references_dialog->open(ctx, info.guid, ReferencesDialog::Mode::REPLACE);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Show in Explorer")) Paths::reveal_in_explorer(p_row);
    char del[48];
    std::snprintf(del, sizeof(del), count > 1 ? "Delete %u Items" : "Delete", count);
    if (ImGui::MenuItem(del)) _delete_selection();
    if (any_folder) {
        if (ImGui::MenuItem("Delete Folder Only")) _delete_folders_only();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Removes the folder and moves its contents to the parent folder");
    }
}

void ContentBrowserPanel::_create_asset(EditorContext& ctx, NewAsset p_kind)
{
    const NewAssetDesc& d = NEW_ASSETS[(size_t)p_kind];
    const std::filesystem::path path = _unique_path(_target_folder(), d.stem, d.ext);
    Error err = Error::FAILED;
    switch (p_kind) {
        case NewAsset::SCENE: { SceneAsset a; a.guid = Guid::generate(); err = a.save(path); } break;
        case NewAsset::TEMPLATE: {
            Scene tmp;
            tmp.initialize();
            SceneFile file;
            file.guid = Guid::generate();
            file.root = Guid::generate();
            file.type = AssetType::TEMPLATE;
            const Entity template_root = tmp.create_persistent(file.root);
            NameComponent name{};
            std::snprintf(name.name, NameComponent::MAX_LENGTH, "%s", path.stem().string().c_str());
            tmp.add<NameComponent>(template_root, name);
            tmp.add<TransformComponent>(template_root);
            err = SceneFile::write(path, tmp, file);
        } break;
        case NewAsset::MATERIAL: { Material a; a.guid = Guid::generate(); err = a.save(path); } break;
        case NewAsset::LOCOMOTION: { LocomotionSet a; a.guid = Guid::generate(); err = a.save(path); } break;
        case NewAsset::PARTICLE: {
            ParticleAsset a;
            a.guid = Guid::generate();
            err = a.save(path);
            if (err == Error::OK && ctx.project) err = a.save_cooked(ctx.project->content_path(a.guid), ParticleProgram{});
        } break;
        case NewAsset::HUMAN: { HumanAsset a; a.guid = Guid::generate(); err = a.save(path); } break;
        case NewAsset::COUNT: break;
    }
    if (err != Error::OK) {
        log_write("Asset Browser: failed to create '%s'.", path.string().c_str());
        return;
    }
    if (ctx.renderer && p_kind == NewAsset::MATERIAL) ctx.renderer->resources.materials.load(path);
    _begin_new(path);
}

void ContentBrowserPanel::_common_assets_menu(EditorContext& ctx)
{
    if (ImGui::MenuItem("New Folder")) _new_folder(ctx);
    if (ImGui::MenuItem("Import...")) _import(ctx);
    ImGui::Separator();
    for (size_t i = 0; i < (size_t)NewAsset::COUNT; ++i) {
        if (ImGui::MenuItem(NEW_ASSETS[i].label)) _create_asset(ctx, (NewAsset)i);
    }
}

}
