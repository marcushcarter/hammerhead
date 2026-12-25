#pragma once
#include <core/rendering/render_path/scene_render_path.h>
#include <core/rendering/features/editor/debug_view_feature.h>
#include <core/rendering/features/editor/grid_feature.h>
#include <core/rendering/features/editor/outline_feature.h>
#include <core/rendering/features/editor/path_trace_feature.h>
#include <core/rendering/features/editor/pick_feature.h>
#include <core/rendering/features/editor/wind_overlay_feature.h>
#include <core/rendering/features/editor/preview_output_feature.h>
#include <core/rendering/features/editor/thumbnail_capture_feature.h>

namespace hh {

struct ShaderWarmupRenderPath : SceneRenderPath
{
    DebugViewFeature debug;
    GridFeature grid;
    OutlineFeature outline;
    WindOverlayFeature wind_overlay;
    PickFeature pick;
    PreviewOutputFeature preview;
    ThumbnailCaptureFeature thumbnail;
    PathTraceFeature tracer;

    void _register_features() override {
        SceneRenderPath::_register_features();
        features.push_back(&debug);
        features.push_back(&grid);
        features.push_back(&wind_overlay);
        features.push_back(&lines);
        features.push_back(&outline);
        features.push_back(&pick);
        features.push_back(&preview);
        features.push_back(&thumbnail);
        features.push_back(&tracer);
    }
};

}
