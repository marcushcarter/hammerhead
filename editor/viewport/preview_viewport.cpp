#include <editor/viewport/preview_viewport.h>
#include <core/rendering/renderer.h>
#include <core/rendering/render_path/editor_render_path.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <editor/viewport/viewport.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace hh {

void PreviewViewport::release()
{
    drag.release();
    cursor_lock.end();
    camera_input = {};
}

void PreviewViewport::draw(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p_min, p_max, ui.color.viewport_back);
    if (size.x < 2.0f || size.y < 2.0f || !ctx.renderer) return;

    ctx.renderer->request_size((uint32_t)ImClamp(size.x, 1.0f, 8192.0f), (uint32_t)ImClamp(size.y, 1.0f, 8192.0f));
    const ViewportView& view = viewport_view();
    if (EditorRenderPath* path = ctx.render_path) {
        const ImVec4 gc = ui_vec4(ui.color.grid);
        const ImVec4 xc = ui_vec4(ui.color.axis_x);
        const ImVec4 zc = ui_vec4(ui.color.axis_z);
        path->grid.show_grid = allow_grid;
        path->grid.show_axes = allow_grid;
        path->grid.grid_color = vec4(gc.x, gc.y, gc.z, gc.w);
        path->grid.axis_x_color = vec4(xc.x, xc.y, xc.z, xc.w);
        path->grid.axis_z_color = vec4(zc.x, zc.y, zc.z, zc.w);
        path->outline.enabled = false;
        path->visibility.freeze = false;
        path->debug.view = (uint32_t)std::clamp(view.debug_view, 0, DEBUG_VIEW_COUNT - 1);
        path->lines.mask = (uint32_t)DebugCategory::GENERAL | (uint32_t)DebugCategory::COLLISION | (uint32_t)DebugCategory::BONES;
        if (debug_lines) debug_lines(debug_draw());

        const char* image = path->ui.viewport_image(ctx.renderer->main_view.graph);
        RenderGraph::ImageResource* res = image ? ctx.renderer->main_view.graph.image_resource(image) : nullptr;
        VkImageView image_view = VK_NULL_HANDLE;
        if (res && res->image && res->image->state.layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) image_view = res->image->image_view;
        if (const VkDescriptorSet set = ctx.imgui->texture_cache.get(image_view)) dl->AddImage((ImTextureID)set, p_min, p_max, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }

    input(p_min, p_max);
}

void PreviewViewport::input(ImVec2 p_min, ImVec2 p_max)
{
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    ImGui::SetCursorScreenPos(p_min);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##preview", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    hovered = ImGui::IsItemHovered();
    view_size = size;
    camera_input = drag.update(hovered, true);

    if (drag.active() && !cursor_lock.active) cursor_lock.begin();
    if (!drag.active() && cursor_lock.active) cursor_lock.end();
    if (cursor_lock.active) {
        float dx = 0.0f;
        float dy = 0.0f;
        cursor_lock.take_delta(dx, dy);
        if (drag.rotating) camera_input.rotate = glm::vec2(dx, dy);
        if (drag.panning) camera_input.pan = glm::vec2(dx, dy);
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }
}

}
