#pragma once
#include <core/assets/human.h>
#include <core/assets/mesh.h>
#include <editor/assets/human_library.h>
#include <editor/assets/rig_preview.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/human/human_face_points.h>
#include <editor/documents/mesh/character_idle.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct DebugDraw;

struct HumanDocument : AssetDocument
{
    static constexpr DocumentKind KIND = DocumentKind::HUMAN;
    static constexpr const char* ICON = ICON_FA_USER;

    HumanAsset asset;
    HumanAsset saved;
    MeshStats mesh_stats;
    RigPreview rig_preview;
    CharacterIdle idle;
    HumanFacePoints face_points;
    HumanLibrary::State state = HumanLibrary::State::PENDING;

    bool _shown = false;
    bool _framed = false;
    uint64_t _applied_version = 0;

    const char* _type_name() const override { return "Human"; }
    const char* status() const;
    void apply(EditorContext& ctx);
    void draw_bones(DebugDraw& r_draw) const;
    void _show(EditorContext& ctx);
    void _frame_head(EditorContext& ctx);
    void _update_idle();

    bool dirty() const override { return asset != saved; }
    Error create(EditorContext& ctx) override;
    void destroy(EditorContext& ctx) override;
    Error save(EditorContext& ctx) override;
    void tick(EditorContext& ctx, float p_dt) override;
};

}
