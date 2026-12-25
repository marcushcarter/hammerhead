#pragma once
#include <core/rendering/render_path/scene_render_path.h>
#include <core/rendering/features/editor/debug_view_feature.h>
#include <core/rendering/features/editor/debug_view.h>
#include <core/rendering/frame_data.h>
#include <core/rendering/features/editor/grid_feature.h>
#include <core/rendering/features/editor/pick_feature.h>
#include <core/rendering/features/editor/wind_overlay_feature.h>
#include <core/rendering/features/editor/outline_feature.h>
#include <core/rendering/features/present/imgui_feature.h>

namespace hh {

struct EditorRenderPath : SceneRenderPath
{
    DebugViewFeature debug;
    GridFeature grid;
    PickFeature pick;
    OutlineFeature outline;
    WindOverlayFeature wind_overlay;

    ImGuiFeature ui;

    bool lit() const override { return !debug.enabled || debug_view_lit(debug.view); }

    bool world_sdf() const override {
        if (!debug.enabled) return false;
        return DEBUG_VIEWS[debug.view < (uint32_t)DEBUG_VIEW_COUNT ? debug.view : 0].inputs & DebugViewInputs::SDF;
    }

    bool irradiance() const override { return debug.enabled && debug_view_irradiance(debug.view); }

    bool temporal() const override { return !debug.enabled || debug_view_temporal(debug.view); }

    void _register_features() override {
        SceneRenderPath::_register_features();
        ui.viewport = "Viewport";
        ui.viewport_fallback = "DisplayColor";
        features.push_back(&debug);
        features.push_back(&grid);
        features.push_back(&wind_overlay);
        features.push_back(&lines);
        features.push_back(&outline);
        features.push_back(&pick);
        features.push_back(&ui);
    }
};

}
