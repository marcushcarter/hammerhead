#pragma once
#include <core/assets/human.h>
#include <core/assets/mesh.h>
#include <editor/assets/builtin_meshes.h>
#include <editor/assets/rig_preview.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/mesh/character_idle.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct HumanDocument : AssetDocument
{
    static constexpr DocumentKind KIND = DocumentKind::HUMAN;
    static constexpr const char* ICON = ICON_FA_USER;

    HumanAsset asset;
    MeshStats mesh_stats;
    RigPreview rig_preview;
    CharacterIdle idle;
    BuiltinMeshes::State state = BuiltinMeshes::State::IDLE;

    bool _shown = false;
    bool _framed = false;
    uint64_t _applied_version = 0;

    const char* _type_name() const override { return "Human"; }
    const char* status() const;
    void _show(EditorContext& ctx);
    void _frame_head(EditorContext& ctx);
    void _update_idle();
    Error create(EditorContext& ctx) override;
    void tick(EditorContext& ctx, float p_dt) override;
};

}
