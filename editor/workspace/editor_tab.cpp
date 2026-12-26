#include <editor/workspace/editor_tab.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <editor/workspace/workspace.h>
#include <imgui.h>
#include <string>

namespace hh {

uint64_t EditorTab::_scene_key() const
{
    const TemplateDocument* t = workspace.scene.active_template();
    return t ? t->guid.value : workspace.scene.guid.value;
}

uint64_t EditorTab::_document_key() const
{
    if (const EditorDocument* d = workspace.active_document) return d->guid.valid() ? d->guid.value : (uint64_t)d->kind + 1;
    return workspace.viewing_asset ? workspace.resource_viewer.guid.value : _scene_key();
}

void EditorTab::_sync_tab()
{
    StackPanel& bench = workspace.workbench;
    const uint64_t key = _document_key();
    if (key == 0) return;
    const bool changed = _seen_key != 0 && key != _seen_key;
    _seen_key = key;
    if (bench._current() == &workspace.graph_view) return;
    if (changed) {
        const auto it = last_tabs.find(key);
        bench.open(it != last_tabs.end() ? it->second : &workspace.content);
    }
    last_tabs[key] = bench._current();
}

void EditorTab::reset()
{
    scene_items.clear();
    last_tabs.clear();
    _seen_key = 0;
}

AssetDocument* EditorTab::document() const
{
    if (workspace.active_document) return nullptr;
    AssetDocument* current = workspace.resource_viewer.document.get();
    if (workspace.viewing_asset) return current;
    const auto it = scene_items.find(_scene_key());
    return it != scene_items.end() && it->second == workspace.resource_viewer.guid ? current : nullptr;
}

Panel* EditorTab::shown() const
{
    AssetDocument* d = document();
    if (!d) return nullptr;
    if (workspace.resource_viewer.particle()) return &workspace.script_editor;
    for (const auto& p : d->layout.panels) if (p->slot() == PanelSlot::BOTTOM) return p.get();
    return nullptr;
}

void EditorTab::open()
{
    if (!workspace.scene_hidden() && workspace.resource_viewer.document) scene_items[_scene_key()] = workspace.resource_viewer.guid;
    workspace.layout.open(&workspace.workbench);
    workspace.workbench.open(this);
}

void EditorTab::tick(EditorContext& ctx)
{
    if (workspace._restore_pending) return;
    _sync_tab();
    if (workspace.scene_hidden() || workspace.workbench._current() != this) return;
    const auto it = scene_items.find(_scene_key());
    if (it == scene_items.end() || it->second == workspace.resource_viewer.guid) return;
    const int tab = workspace.resource_viewer._find_tab(it->second);
    if (tab < 0 || !workspace.resource_viewer.activate(ctx, (size_t)tab)) scene_items.erase(it);
}

const char* EditorTab::title() const
{
    const Panel* p = shown();
    return p ? p->name() : name();
}

const char* EditorTab::icon() const
{
    const Panel* p = shown();
    return p && p->icon() ? p->icon() : ICON_FA_PEN_TO_SQUARE;
}

ImVec2 EditorTab::window_padding() const
{
    const Panel* p = shown();
    return p ? p->window_padding() : ImVec2(0.0f, 0.0f);
}

ImGuiWindowFlags EditorTab::window_flags() const
{
    const Panel* p = shown();
    return p ? p->window_flags() : ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
}

void EditorTab::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    Panel* p = shown();
    if (!p) return;
    AssetDocument& d = *document();
    r_row.save(ctx, d);
    r_row.text((d.path.stem().string() + (d.dirty() ? "*" : "")).c_str());
    r_row.gap();
    p->draw_header(ctx, r_row);
}

void EditorTab::draw_contents(EditorContext& ctx)
{
    if (Panel* p = shown()) {
        ImGui::BeginDisabled(document()->locked(ctx));
        p->draw_contents(ctx);
        ImGui::EndDisabled();
        return;
    }
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::GetContentRegionAvail();
    const char* text = document() ? "Nothing to edit here for this asset" : "Click Edit Script on a particle to edit it here";
    ui_text_centered(ImGui::GetWindowDrawList(), a, ImVec2(a.x + size.x, a.y + size.y), ui_style().color.text_dim, text);
}

}
