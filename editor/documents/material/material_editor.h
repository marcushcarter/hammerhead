#pragma once
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <editor/application/editor_context.h>
#include <editor/assets/preview/preview_shapes.h>
#include <editor/viewport/material_preview_view.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <unordered_map>
#include <vector>

namespace hh {

struct MaterialDocument;

struct MaterialEditor
{
    static constexpr float PREVIEW_HEIGHT_EMS = 13.0f;
    static constexpr uint32_t LIST_ROWS = 6;
    static constexpr uint32_t NO_SLOT = 0xFFFFFFFFu;

    static constexpr float SLOT_NAME_SHARE = 0.4f;

    struct MeshContext {
        Guid mesh;
        std::vector<Guid> materials;
        std::vector<std::string> slot_names;
        bool in_viewer = false;
        bool has_slots = true;
    };

    struct ListRow {
        Guid guid;
        uint32_t slot = NO_SLOT;
    };

    std::unique_ptr<MaterialDocument> document;
    std::vector<std::unique_ptr<MaterialDocument>> parked;
    std::unordered_map<Guid, PreviewShape> choices;
    std::array<std::future<MaterialPreviewMesh>, (size_t)PreviewShape::COUNT> _cooking;
    MaterialPreviewView preview;
    bool viewing_mesh = false;

    Guid _pending;
    std::filesystem::path _pending_path;
    Guid _context_mesh;
    Guid _listed;
    char _search[128] = {};
    bool _keep_open = false;
    bool _focused = false;
    bool _sections_opened = false;
    int _drawn_frame = -2;
    uint32_t _hovered_slot = 0;
    int _hovered_frame = -2;

    MaterialEditor();
    ~MaterialEditor();

    void open(Guid p_guid, const std::filesystem::path& p_path);
    void refresh(EditorContext& ctx);
    void release(EditorContext& ctx);
    void tick(EditorContext& ctx);
    void draw(EditorContext& ctx);

    bool dirty() const;
    bool any_dirty() const;
    bool takes_save() const;
    Error save(EditorContext& ctx);
    void save_all(EditorContext& ctx);
    void revert(EditorContext& ctx);
    bool confirm_discard_all(EditorContext& ctx);
    uint32_t highlighted_scene_slot() const;

    MeshContext _mesh_context(EditorContext& ctx) const;
    MaterialDocument* _find(Guid p_guid) const;
    void _open_pending(EditorContext& ctx);
    void _drop_deleted(EditorContext& ctx);
    void _follow_context(EditorContext& ctx, const MeshContext& p_context);
    std::vector<ListRow> _rows(EditorContext& ctx, const MeshContext& p_context) const;
    void _draw_list(EditorContext& ctx, const MeshContext& p_context);
    void _draw_row(EditorContext& ctx, const MeshContext& p_context, Guid p_guid, uint32_t p_slot, bool p_striped, float p_width, float p_row_h);
    void _draw_properties(EditorContext& ctx);
    bool _shape_available(EditorContext& ctx, PreviewShape p_shape);
    void _draw_shapes(ImVec2 p_min, float p_size, PreviewShape& r_shape);
    static float preview_button();
    void _draw_preview(EditorContext& ctx);
};

}
