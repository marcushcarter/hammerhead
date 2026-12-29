#include <core/assets/asset_common.h>
#include <editor/workspace/workspace.h>
#include <core/rendering/renderer.h>
#include <core/project/project.h>
#include <editor/documents/document_manager.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/material/material_document.h>
#include <editor/assets/asset_registry.h>
#include <editor/layout/document_layout.h>
#include <editor/modes/object_mode.h>
#include <editor/tools/settings/editor_settings_tool.h>
#include <editor/tools/settings/project_settings_tool.h>
#include <editor/tools/version_control/version_control_tool.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <iterator>
#include <vector>

namespace hh {

void Workspace::initialize()
{
    modes.push_back(std::make_unique<ObjectMode>());
    layout.center = &viewport;
    version_control = std::make_unique<ToolPanel>(std::make_unique<VersionControlTool>(), "Version Control", ICON_FA_CODE_BRANCH);
    editor_settings = std::make_unique<ToolPanel>(std::make_unique<EditorSettingsTool>(), "Editor Settings", ICON_FA_GEAR);
    project_settings = std::make_unique<ToolPanel>(std::make_unique<ProjectSettingsTool>(), "Project Settings", ICON_FA_WRENCH);
    workbench.add(&content, false);
    workbench.add(&editor_tab, false);
    workbench.add(&graph_view, false);
    layout.add(&workbench, DockZone::BOTTOM);
    _default_slots = layout.slots;
}

static ViewerKind _viewer_kind(AssetType p_type)
{
    switch (p_type) {
        case AssetType::ANIMATION: return ViewerKind::ANIMATION;
        case AssetType::MESH: return ViewerKind::MESH;
        case AssetType::PARTICLE: return ViewerKind::PARTICLE;
        case AssetType::HUMAN: return ViewerKind::HUMAN;
        default: return ViewerKind::NONE;
    }
}

void Workspace::_show_tab(PropertiesTab p_tab)
{
    active_document = nullptr;
    if (viewing_asset && !PropertiesPanel::has_tab(resource_viewer.kind, p_tab)) viewing_asset = false;
    scene.properties.tabs[viewing_asset ? (size_t)resource_viewer.kind : 0] = p_tab;
}

bool Workspace::view_asset(EditorContext& ctx, AssetType p_type, Guid p_guid, const std::filesystem::path& p_path)
{
    if (p_type == AssetType::MATERIAL) {
        material_editor.open(p_guid, p_path);
        _show_tab(PropertiesTab::MATERIAL);
        return true;
    }
    if (p_type == AssetType::TEXTURE) {
        textures.open(ctx, p_guid, p_path);
        _show_tab(PropertiesTab::TEXTURE);
        return true;
    }
    const ViewerKind kind = _viewer_kind(p_type);
    if (kind == ViewerKind::NONE) return false;
    if (!resource_viewer.open_document(ctx, kind, p_guid, p_path)) return false;
    viewing_asset = true;
    active_document = nullptr;
    resource_viewer.inspect(ctx);
    return true;
}

bool Workspace::confirm_discard_viewer(EditorContext& ctx)
{
    const bool viewer_dirty = resource_viewer.any_dirty();
    const bool material_dirty = material_editor.any_dirty();
    if (viewer_dirty && !resource_viewer.confirm_discard_all(ctx)) return false;
    if (material_dirty && !material_editor.confirm_discard_all(ctx)) return false;
    return true;
}

void Workspace::reset_layout()
{
    layout.reset(_default_slots);
    workbench.reset();
}

void Workspace::_release_tools(EditorContext& ctx)
{
    resource_viewer.release(ctx);
    editor_tab.reset();
    material_editor.release(ctx);
    textures.release(ctx);
    particle_scripts.release();
    version_control->release(ctx);
    editor_settings->release(ctx);
    project_settings->release(ctx);
    active_document = nullptr;
}

void Workspace::shutdown(EditorContext& ctx)
{
    _release_tools(ctx);
    scene.shutdown(ctx);
    content.shutdown();
    gpu_profiler.shutdown();
    memory.shutdown();
}

void Workspace::reset(EditorContext& ctx)
{
    _release_tools(ctx);
    scene.reset(ctx);
}

std::string Workspace::document_name() const
{
    if (!active_document && material_editor.takes_save()) return material_editor.document->path.filename().string();
    if (viewed_asset()) return resource_viewer.path.filename().string();
    if (active_document) {
        if (const std::filesystem::path* p = active_document->asset_path()) return p->filename().string();
        return active_document->title();
    }
    return scene.document_name();
}

bool Workspace::dirty() const
{
    if (material_editor.any_dirty() || (project_settings->_created && project_settings->tool->dirty())) return true;
    if (active_document) return active_document->dirty();
    if (resource_viewer.dirty()) return true;
    return !viewing_asset && scene.dirty();
}

Error Workspace::save(EditorContext& ctx)
{
    Error result = Error::OK;
    const auto keep = [&](Error p_error) { if (result == Error::OK) result = p_error; };
    material_editor.save_all(ctx);
    if (project_settings->_created && project_settings->tool->dirty()) keep(project_settings->tool->save(ctx));
    if (active_document) {
        if (!active_document->locked(ctx)) keep(active_document->save(ctx));
        return result;
    }
    if (resource_viewer.dirty()) keep(resource_viewer.save(ctx));
    if (!viewing_asset) keep(scene.save(ctx));
    return result;
}

void Workspace::tick(EditorContext& ctx)
{
    _sync_documents(ctx);
    _restore_tabs(ctx);
    resource_viewer.sync_files(ctx);
    if (resource_viewer.scene_picked(ctx)) viewing_asset = false;
    editor_tab.tick(ctx);
    ctx.mode = &active_mode();
    scene.properties.kind = viewing_asset && !active_document ? resource_viewer.kind : ViewerKind::NONE;
    material_editor.viewing_mesh = scene.properties.kind != ViewerKind::NONE;
    material_editor.tick(ctx);
    textures.tick(ctx);
    particle_scripts.tick(ctx);
    scene.tick(ctx);
}

Workspace::OpenTabs Workspace::open_tabs() const
{
    if (_restore_pending) return _restore;
    OpenTabs tabs;
    for (const auto& t : scene.templates) tabs.open.push_back(t->guid);
    for (const ResourceViewerPanel::Tab& t : resource_viewer.tabs) tabs.open.push_back(t.guid);
    if (viewing_asset) tabs.active = resource_viewer.guid;
    else if (const TemplateDocument* t = scene.active_template()) tabs.active = t->guid;
    return tabs;
}

void Workspace::restore_tabs(OpenTabs p_tabs)
{
    _restore = std::move(p_tabs);
    _restore_pending = true;
}

void Workspace::_restore_tabs(EditorContext& ctx)
{
    if (!_restore_pending || !ctx.assets || ctx.assets->dirty || scene._has_pending) return;
    _restore_pending = false;
    const OpenTabs saved = std::move(_restore);
    _restore = {};
    for (const Guid guid : saved.open) {
        const AssetRegistry::Entry* e = ctx.assets->find(guid);
        if (!e) continue;
        if (e->type == AssetType::TEMPLATE) {
            scene.open_template(ctx, guid, e->path);
            continue;
        }
        const ViewerKind kind = _viewer_kind(e->type);
        if (kind == ViewerKind::NONE || resource_viewer._find_tab(guid) >= 0) continue;
        ResourceViewerPanel::Tab tab;
        tab.kind = kind;
        tab.guid = guid;
        tab.path = e->path;
        tab.restored = true;
        resource_viewer.tabs.push_back(std::move(tab));
    }

    int32_t active = SceneDocument::SCENE;
    for (int32_t i = 0; i < (int32_t)scene.templates.size(); i++) if (scene.templates[i]->guid == saved.active) active = i;
    scene.activate(ctx, active);
    const int asset = resource_viewer._find_tab(saved.active);
    if (asset < 0) return;
    const AssetRegistry::Entry* e = ctx.assets->find(saved.active);
    const std::filesystem::path path = e->path;
    view_asset(ctx, e->type, saved.active, path);
}

void Workspace::_sync_documents(EditorContext& ctx)
{
    if (!ctx.documents) return;
    bool found = false;
    for (auto& d : ctx.documents->documents) {
        if (d->_focus_request) {
            d->_focus_request = false;
            active_document = d.get();
        }
        found |= d.get() == active_document;
    }
    if (!found) active_document = nullptr;
    if (scene.focus_request) {
        scene.focus_request = false;
        active_document = nullptr;
    }
}

void Workspace::_sync_document_panels(EditorContext& ctx)
{
    std::vector<Panel*> panels;
    bool locked = false;
    if (DocumentLayout* doc = active_document ? active_document->panels() : nullptr) {
        for (auto& p : doc->panels) panels.push_back(p.get());
        locked = active_document->locked(ctx);
    } else if (!active_document) {
        panels = { &scene.scene_panel, &scene.properties };
    }
    const DockZone side[2] = { layout.document_zone(&scene.scene_panel, DockZone::RIGHT_TOP), layout.document_zone(&scene.properties, DockZone::RIGHT_BOTTOM) };
    std::vector<DockLayout::Slot> slots;
    uint32_t side_count = 0;
    for (Panel* p : panels) {
        const DockZone fallback = p->slot() == PanelSlot::BOTTOM ? DockZone::BOTTOM : side[std::min(side_count++, 1u)];
        slots.push_back({ p, layout.document_zone(p, fallback), true });
    }
    layout.set_document(slots, locked);
}

static constexpr int32_t ASSET_TAB = -1000;

struct DocumentTab
{
    int32_t index = SceneDocument::SCENE;
    EditorDocument* document = nullptr;
    std::string name;
    const char* icon = nullptr;
    bool active = false;
    bool closable = false;
    bool dirty = false;
};

float Workspace::draw_tabs(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    std::vector<DocumentTab> tabs;
    tabs.push_back({ SceneDocument::SCENE, nullptr, scene._name.empty() ? std::string("No Scene") : std::filesystem::path(scene._name).stem().string(), ICON_FA_MOUNTAIN_SUN, !active_document && !viewing_asset && scene.active == SceneDocument::SCENE, false, scene.scene_dirty() });
    for (int32_t i = 0; i < (int32_t)scene.templates.size(); i++) tabs.push_back({ i, nullptr, scene.templates[i]->name(), ICON_FA_BOX, !active_document && !viewing_asset && scene.active == i, true, scene.templates[i]->dirty() });
    if (ctx.documents) {
        for (auto& d : ctx.documents->documents) {
            const std::filesystem::path* p = d->asset_path();
            tabs.push_back({ SceneDocument::SCENE, d.get(), p ? p->filename().string() : std::string(d->title()), p ? ContentBrowserPanel::icon_for(*p, false) : ICON_FA_FILE, d.get() == active_document, true, d->dirty() });
        }
    }
    for (size_t i = 0; i < resource_viewer.tabs.size(); i++) {
        const ResourceViewerPanel::Tab& at = resource_viewer.tabs[i];
        tabs.push_back({ ASSET_TAB - (int32_t)i, nullptr, at.path.filename().string(), ContentBrowserPanel::icon_for(at.path, false), viewing_asset && !active_document && at.guid == resource_viewer.guid, true, resource_viewer.tab_dirty(i) });
    }

    const float h = ImFloor(p_max.y - p_min.y - ui.space.xs);
    const float y0 = p_max.y - h;
    const float pad = ui.titlebar.tab_pad_x;
    const float icon_w = ImGui::GetFontSize() * 1.2f;
    const float close_w = h;
    const float max_w = ImFloor(ImGui::GetFontSize() * 16.0f);
    const auto own_width = [&](const DocumentTab& t) { return ImMin(max_w, pad * 2.0f + icon_w + ui.space.md + ImGui::CalcTextSize(t.name.c_str()).x + (t.closable ? close_w : 0.0f)); };
    float natural = 0.0f;
    for (const DocumentTab& t : tabs) natural += own_width(t) + ui.titlebar.tab_inner_spacing;
    const float avail = ImMax(1.0f, p_max.x - p_min.x);
    const float squeeze = natural > avail ? avail / natural : 1.0f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float x = p_min.x;
    int clicked = -1;
    int closed = -1;
    for (int i = 0; i < (int)tabs.size(); i++) {
        const DocumentTab& t = tabs[i];
        const float own = own_width(t);
        const float w = ImMax(icon_w + pad * 2.0f, ImFloor(own * squeeze));
        const ImVec2 a(x, y0);
        const ImVec2 b(ImMin(x + w, p_max.x), p_max.y);
        x = b.x + ui.titlebar.tab_inner_spacing;
        if (b.x <= a.x) break;

        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(a);
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("##tab", ImVec2(b.x - a.x, b.y - a.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle)) {
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) { if (t.closable) closed = i; }
            else clicked = i;
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", t.name.c_str());
        dl->AddRectFilled(a, b, t.active ? ui.color.panel : (hovered ? ui.color.tab_hover : ui.color.tab), ui.titlebar.tab_rounding, ImDrawFlags_RoundCornersTop);

        float label_x1 = b.x - pad;
        if (t.closable) {
            const ImVec2 ca(b.x - close_w, a.y);
            label_x1 = ca.x;
            ImGui::SetCursorScreenPos(ca);
            if (ImGui::InvisibleButton("##close", ImVec2(close_w, h))) closed = i;
            const bool close_hot = ImGui::IsItemHovered();
            const ImVec2 cb(b.x, b.y);
            if (close_hot) dl->AddRectFilled(ImVec2(ca.x + 3.0f, ca.y + 3.0f), ImVec2(cb.x - 3.0f, cb.y - 3.0f), ui.color.tool_hover, ui.radius.sm);
            if (hovered || close_hot || t.active) ui_text_centered(dl, ca, cb, ui.color.text_dim, ICON_FA_XMARK);
            else if (t.dirty) ui_text_centered(dl, ca, cb, ui.color.text_dim, ICON_FA_CIRCLE);
        }
        ImGui::PopID();

        const ImU32 col = t.active ? ui.color.text_hi : ui.color.text_dim;
        const float ty = ImFloor(a.y + (h - ImGui::GetFontSize()) * 0.5f);
        dl->PushClipRect(a, ImVec2(label_x1, b.y), true);
        const ImVec2 is = ImGui::CalcTextSize(t.icon);
        dl->AddText(ImVec2(ImFloor(a.x + pad + (icon_w - is.x) * 0.5f), ty), col, t.icon);
        const float tx = a.x + pad + icon_w + ui.space.md;
        char label[256];
        std::snprintf(label, sizeof(label), "%s%s", t.name.c_str(), t.dirty && !t.closable ? "*" : "");
        const std::string fit = ui_ellipsize(label, label_x1 - tx);
        dl->AddText(ImVec2(tx, ty), col, fit.c_str());
        dl->PopClipRect();
    }

    if (clicked >= 0) {
        const DocumentTab& t = tabs[clicked];
        active_document = t.document;
        viewing_asset = t.index <= ASSET_TAB;
        if (viewing_asset && resource_viewer.activate(ctx, (size_t)(ASSET_TAB - t.index))) resource_viewer.inspect(ctx);
        else if (!t.document) scene.activate(ctx, t.index);
    }
    if (closed >= 0) {
        const DocumentTab& t = tabs[closed];
        if (t.index <= ASSET_TAB) resource_viewer.close_tab(ctx, (size_t)(ASSET_TAB - t.index));
        else if (t.document) ctx.documents->close(t.document->kind, t.document->guid);
        else if (t.index >= 0) scene.close_template(ctx, t.index, false);
    }
    return x;
}

void Workspace::draw(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    _sync_document_panels(ctx);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui.color.editor_border);
    ImGui::Begin("##EditorHost", nullptr,
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
    );
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 extent = ImGui::GetContentRegionAvail();
    layout.draw(ctx, origin, ImVec2(origin.x + extent.x, origin.y + extent.y));
    ImGui::End();

    if (resource_viewer.tabs.empty()) viewing_asset = false;
    else if (resource_viewer.kind == ViewerKind::NONE && viewing_asset && resource_viewer.activate(ctx, resource_viewer.tabs.size() - 1)) resource_viewer.inspect(ctx);
    scene.end_frame();
}

}
