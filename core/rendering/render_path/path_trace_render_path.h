#pragma once
#include <core/rendering/render_path/render_path.h>
#include <core/rendering/features/editor/path_trace_feature.h>

namespace hh {

struct PathTraceRenderPath : RenderPath
{
    PathTraceFeature tracer;

    bool lit() const override { return false; }
    bool temporal() const override { return false; }

    void _register_features() override { features.push_back(&tracer); }
};

}
