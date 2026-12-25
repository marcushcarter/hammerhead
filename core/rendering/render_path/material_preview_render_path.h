#pragma once
#include <core/rendering/render_path/render_path.h>
#include <core/rendering/features/editor/material_preview_feature.h>

namespace hh {

struct MaterialPreviewRenderPath : RenderPath
{
    MaterialPreviewFeature preview;

    bool lit() const override { return false; }
    bool temporal() const override { return false; }

    void _register_features() override { features.push_back(&preview); }
};

}
