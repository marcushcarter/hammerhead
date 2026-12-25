#pragma once
#include <core/rendering/render_path/scene_render_path.h>
#include <core/rendering/features/editor/debug_view_feature.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <core/rendering/features/editor/grid_feature.h>
#include <core/rendering/features/editor/outline_feature.h>

namespace hh {

struct PreviewRenderPath : SceneRenderPath
{
    DebugViewFeature debug;
    GridFeature grid;
    OutlineFeature outline;

    bool lit() const override { return !debug.enabled || debug_view_lit(debug.view); }

    bool irradiance() const override { return debug.enabled && debug_view_irradiance(debug.view); }

    bool temporal() const override { return !debug.enabled || debug_view_temporal(debug.view); }

    void _register_features() override {
        SceneRenderPath::_register_features();
        features.push_back(&debug);
        features.push_back(&grid);
        features.push_back(&lines);
        features.push_back(&outline);
    }

    void _export_images(RenderGraph& g) override {
        if (const char* image = Feature::overlay_target(g)) g.export_image(image);
    }
};

}
