#pragma once
#include <core/assets/material_asset.h>
#include <editor/documents/asset_document.h>
#include <editor/ui/ui_style.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct MaterialDocument : AssetDocument
{
    static constexpr DocumentKind KIND = DocumentKind::MATERIAL;
    static constexpr const char* ICON = ICON_FA_PALETTE;

    MaterialAsset material;
    MaterialAsset saved;

    const char* _type_name() const override { return "Material"; }

    bool dirty() const override { return material != saved; }
    Error create(EditorContext& ctx) override;
    void destroy(EditorContext& ctx) override;
    Error save(EditorContext& ctx) override;
    void tick(EditorContext&, float) override {}
};

}
