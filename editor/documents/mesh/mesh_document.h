#pragma once
#include <core/animation/hair_sim.h>
#include <core/assets/mesh.h>
#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/rig_preview.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/mesh/character_idle.h>
#include <editor/ui/ui_style.h>
#include <IconsFontAwesome6.h>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace hh {

struct MeshDocument : AssetDocument
{
    static constexpr DocumentKind KIND = DocumentKind::MESH;
    static constexpr const char* ICON = ICON_FA_CUBE;
    static constexpr double STATS_POLL_S = 1.0;
    static constexpr float HAIR_SWING_MAX = 1.5f;
    static constexpr float HEAD_VIEW_FOV = 26.0f;
    static constexpr float HEAD_VIEW_DISTANCE = 0.85f;
    static constexpr vec3 HEAD_VIEW_OFFSET = vec3(0.0f, -0.044f, -0.072f);

    MeshStats mesh_stats;
    RigPreview rig_preview;
    CharacterIdle idle;
    bool character = false;
    bool hair_physics = true;
    float hair_swing = 1.0f;
    HairSim hair;
    bool detect_character = false;

    std::vector<Guid> materials;
    std::vector<Guid> saved_materials;
    std::vector<Guid> _preview_materials;
    std::vector<std::string> slot_names;

    std::filesystem::file_time_type _stats_time{};
    double _stats_poll = -1.0e9;
    double _materials_poll = -1.0e9;
    uint32_t _hovered_slot = 0;
    int _hovered_slot_frame = -2;
    bool _framed = false;
    uint64_t _framed_version = 0;
    uint64_t _applied_version = 0;
    bool _character_shown = false;
    uint64_t _hair_version = UINT64_MAX;
    std::optional<OrbitCamera> _static_orbit;

    const char* _type_name() const override { return "Mesh"; }
    void _refresh_stats(EditorContext& ctx);
    void _refresh_materials(EditorContext& ctx);

    void hover_slot(uint32_t p_slot);
    uint32_t highlighted_slot() const;
    void _frame(EditorContext& ctx);
    void _update_character();
    HairSim::Bones _hair_bones() const;
    void _update_hair(EditorContext& ctx);
    void _frame_head();
    void reframe();

    bool materials_dirty() const { return materials != saved_materials; }
    // The mesh itself is fixed at import; only its material slots are edited here.
    bool dirty() const override { return materials_dirty(); }
    Error create(EditorContext& ctx) override;
    Error save(EditorContext& ctx) override;
    void tick(EditorContext& ctx, float p_dt) override;
};

}
