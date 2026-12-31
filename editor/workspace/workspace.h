#pragma once
#include <core/base/error.h>
#include <editor/application/editor_context.h>
#include <editor/assets/browser/content_browser_panel.h>
#include <editor/assets/browser/resource_viewer_panel.h>
#include <editor/assets/browser/textures_tab.h>
#include <editor/documents/material/material_editor.h>
#include <editor/documents/scene/scene_document.h>
#include <editor/export/build_panel.h>
#include <editor/layout/dock_layout.h>
#include <editor/layout/stack_panel.h>
#include <editor/modes/editor_mode.h>
#include <editor/workspace/editor_tab.h>
#include <editor/workspace/viewport_panel.h>
#include <editor/tools/gpu_profiler_panel.h>
#include <editor/tools/graph_view_panel.h>
#include <editor/tools/memory_panel.h>
#include <editor/tools/script_editor/script_editor_panel.h>
#include <editor/tools/tool_panel.h>
#include <memory>
#include <string>
#include <vector>

namespace hh {

struct EditorDocument;

struct Workspace
{
    DockLayout layout;
    std::vector<DockLayout::Slot> _default_slots;
    SceneDocument scene;
    ViewportPanel viewport{ *this };
    StackPanel workbench{ "Workbench", ICON_FA_TABLE_COLUMNS };
    std::vector<std::unique_ptr<EditorMode>> modes;
    uint32_t mode = 0;
    ContentBrowserPanel content;
    ResourceViewerPanel resource_viewer;
    MaterialEditor material_editor;
    TexturesTab textures;
    BuildPanel build;
    GraphViewPanel graph_view;
    ScriptEditorPanel script_editor;
    EditorTab editor_tab{ *this };
    ParticleScriptCompiler particle_scripts;
    GpuProfilerPanel gpu_profiler;
    MemoryPanel memory;
    std::unique_ptr<ToolPanel> version_control;
    std::unique_ptr<ToolPanel> editor_settings;
    std::unique_ptr<ToolPanel> project_settings;
    EditorDocument* active_document = nullptr;
    bool viewing_asset = false;

    bool scene_hidden() const { return viewing_asset || active_document; }
    AssetDocument* viewed_asset() const { return viewing_asset && !active_document ? resource_viewer.document.get() : nullptr; }

    struct OpenTabs {
        std::vector<Guid> open;
        Guid active;
    };
    OpenTabs _restore;
    bool _restore_pending = false;

    void _release_tools(EditorContext& ctx);
    void _sync_documents(EditorContext& ctx);
    void _restore_tabs(EditorContext& ctx);
    void _sync_document_panels(EditorContext& ctx);
    EditorMode& active_mode() { return *modes[mode < modes.size() ? mode : 0]; }
    float draw_tabs(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max);

    void _show_tab(PropertiesTab p_tab);
    bool view_asset(EditorContext& ctx, AssetType p_type, Guid p_guid, const std::filesystem::path& p_path);
    bool confirm_discard_viewer(EditorContext& ctx);
    OpenTabs open_tabs() const;
    void restore_tabs(OpenTabs p_tabs);
    void reset_layout();
    void initialize();
    void shutdown(EditorContext& ctx);
    void reset(EditorContext& ctx);

    std::string document_name() const;
    bool dirty() const;
    Error save(EditorContext& ctx);

    void tick(EditorContext& ctx);
    void draw(EditorContext& ctx);
};

}
