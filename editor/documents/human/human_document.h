#pragma once
#include <core/assets/human_asset.h>
#include <core/assets/mesh.h>
#include <editor/assets/human/human_library.h>
#include <editor/assets/human/human_shapes.h>
#include <editor/assets/preview/rig_preview.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/mesh/character_idle.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct DebugDraw;
enum class PropertiesTab : uint8_t;

struct HumanDocument : AssetDocument
{
    static constexpr DocumentKind KIND = DocumentKind::HUMAN;
    static constexpr const char* ICON = ICON_FA_USER;

    PropertiesTab section = {};
    HumanAsset asset;
    HumanAsset saved;
    MeshStats mesh_stats;
    RigPreview rig_preview;
    CharacterIdle idle;
    HumanShape shape;
    HumanLibrary::State state = HumanLibrary::State::PENDING;

    bool _shown = false;
    bool _framed = false;
    HumanPhenotype _posed;
    HumanBody _posed_body;

    const char* _type_name() const override { return "Human"; }
    const char* status() const;
    void apply(EditorContext& ctx);
    void draw_bones(DebugDraw& r_draw) const;
    static bool load_base(EditorContext& ctx);
    void _show(EditorContext& ctx);
    void _frame_head();
    void _fit_body();
    void _update_idle();

    bool dirty() const override { return asset != saved; }
    Error create(EditorContext& ctx) override;
    void destroy(EditorContext& ctx) override;
    Error save(EditorContext& ctx) override;
    void tick(EditorContext& ctx, float p_dt) override;
};

}
