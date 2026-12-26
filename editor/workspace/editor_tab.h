#pragma once
#include <core/assets/guid.h>
#include <editor/layout/panel.h>
#include <IconsFontAwesome6.h>
#include <cstdint>
#include <unordered_map>

namespace hh {

struct Workspace;
struct AssetDocument;

struct EditorTab : Panel
{
    Workspace& workspace;
    std::unordered_map<uint64_t, Guid> scene_items;
    std::unordered_map<uint64_t, Panel*> last_tabs;
    uint64_t _seen_key = 0;

    explicit EditorTab(Workspace& r_workspace) : workspace(r_workspace) {}

    uint64_t _scene_key() const;
    uint64_t _document_key() const;
    void _sync_tab();
    void reset();
    AssetDocument* document() const;
    Panel* shown() const;
    void open();
    void tick(EditorContext& ctx);

    const char* name() const override { return "Editor"; }
    const char* title() const override;
    const char* icon() const override;
    ImVec2 window_padding() const override;
    ImGuiWindowFlags window_flags() const override;
    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
