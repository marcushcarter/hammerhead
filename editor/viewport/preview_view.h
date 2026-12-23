#pragma once
#include <core/base/error.h>
#include <core/rendering/debug_draw.h>
#include <core/rendering/render_view.h>
#include <core/scene/scene.h>
#include <imgui.h>

namespace hh {

struct EditorContext;
struct PreviewRenderPath;
struct Camera;

struct PreviewView
{
    static constexpr uint32_t MAX_SIZE = 4096;
    static constexpr uint32_t NO_SLOT = 0xFFFFFFFFu;

    RenderView view;
    PreviewRenderPath* path = nullptr;
    DebugDraw lines;
    bool grid = true;
    bool studio = false;
    uint32_t debug_view = 0;
    bool wireframe = false;
    bool freeze = false;
    bool collect_stats = false;
    Entity highlight_entity{ Entity::INVALID_INDEX, 0 };
    uint32_t highlight_slot = NO_SLOT;
    Entity _outlined{ Entity::INVALID_INDEX, 0 };

    Error _ensure(EditorContext& ctx, uint32_t p_width, uint32_t p_height);
    void reset();
    void destroy(EditorContext& ctx);
    void draw(EditorContext& ctx, const Scene& p_scene, const Camera& p_camera, ImVec2 p_min, ImVec2 p_max);
};

}
