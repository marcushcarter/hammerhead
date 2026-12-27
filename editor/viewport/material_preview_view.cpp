#include <editor/viewport/material_preview_view.h>
#include <core/rendering/renderer.h>
#include <core/rendering/render_path/material_preview_render_path.h>
#include <editor/assets/material_preview_mesh.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/application/editor_context.h>
#include <editor/ui/ui_style.h>
#include <imgui_internal.h>
#include <cstring>

namespace hh {

static constexpr uint32_t GRAPH_SIZE = 16;

Error MaterialPreviewView::set_mesh(EditorContext& ctx, PreviewShape p_shape, const MaterialPreviewMesh& p_mesh)
{
    using enum Error;
    if (p_mesh.empty()) return FAILED;
    const VkDeviceSize nodes = p_mesh.nodes.size() * sizeof(MaterialPreviewMesh::Node);
    const VkDeviceSize triangles = p_mesh.triangles.size() * sizeof(MaterialPreviewMesh::Triangle);
    const VkDeviceSize attributes = p_mesh.attributes.size() * sizeof(MaterialPreviewMesh::Attributes);
    drivers::DeviceDriverVulkan::BufferCreateInfo ci{};
    ci.size = nodes + triangles + attributes;
    ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    ci.name = "material_preview_mesh";
    drivers::DeviceDriverVulkan& dd = *ctx.renderer->dd;
    drivers::DeviceDriverVulkan::Buffer buffer = dd.buffer_create(ci);
    ERR_FAIL_COND_V(!buffer.buffer, FAILED);
    const drivers::DeviceDriverVulkan::BufferUpload uploads[] = {
        { &buffer, p_mesh.nodes.data(), nodes, 0 },
        { &buffer, p_mesh.triangles.data(), triangles, nodes },
        { &buffer, p_mesh.attributes.data(), attributes, nodes + triangles },
    };
    if (dd.buffer_upload_batch(uploads, (uint32_t)std::size(uploads)) != OK) {
        dd.buffer_free(buffer);
        return FAILED;
    }
    const size_t i = (size_t)p_shape;
    if (meshes[i].buffer) _retired.push_back({ {}, meshes[i], ctx.renderer->frame_number });
    meshes[i] = buffer;
    _node_counts[i] = (uint32_t)p_mesh.nodes.size();
    _triangle_counts[i] = (uint32_t)p_mesh.triangles.size();
    return OK;
}

Error MaterialPreviewView::_ensure(EditorContext& ctx)
{
    using enum Error;
    if (path) return OK;
    Renderer& r = *ctx.renderer;
    Error err = r.view_create(view, GRAPH_SIZE, GRAPH_SIZE);
    ERR_FAIL_COND_V(err != OK, err);
    path = new MaterialPreviewRenderPath();
    path->ctx = r.make_context(view);
    err = path->create_resources();
    if (err != OK) {
        delete path;
        path = nullptr;
        r.view_destroy(view);
        log_write("MaterialPreviewView: render path creation failed.");
        return err;
    }
    view.path = path;
    return OK;
}

bool MaterialPreviewView::Input::operator==(const Input& p_other) const
{
    return shape == p_other.shape && width == p_other.width && height == p_other.height && textures == p_other.textures && std::memcmp(&material, &p_other.material, sizeof(material)) == 0;
}

void MaterialPreviewView::_retire_image(EditorContext& ctx)
{
    if (!image.image) return;
    ctx.imgui->texture_cache.retire(image.image_view, ctx.renderer->frame_number, ctx.renderer->frame_count);
    _retired.push_back({ std::move(image), {}, ctx.renderer->frame_number });
    image = {};
}

void MaterialPreviewView::_collect(EditorContext& ctx, bool p_all)
{
    std::erase_if(_retired, [&](Retired& r_retired) {
        if (!p_all && ctx.renderer->frame_number < r_retired.frame + ctx.renderer->frame_count) return false;
        if (r_retired.image.image) ctx.renderer->dd->image_free(r_retired.image);
        if (r_retired.buffer.buffer) ctx.renderer->dd->buffer_free(r_retired.buffer);
        return true;
    });
}

Error MaterialPreviewView::_resize(EditorContext& ctx, uint32_t p_width, uint32_t p_height)
{
    using enum Error;
    if (image.image && image.extent.width == p_width && image.extent.height == p_height) return OK;
    _retire_image(ctx);
    drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
    ci.name = "material_preview_output";
    ci.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image = ctx.renderer->dd->image_create_dedicated(ci, { p_width, p_height });
    return image.image ? OK : FAILED;
}

Error MaterialPreviewView::_render(EditorContext& ctx, const Input& p_input)
{
    using enum Error;
    Error err = _resize(ctx, p_input.width, p_input.height);
    if (err != OK) return err;
    const size_t i = (size_t)p_input.shape;
    MaterialPreviewFeature& preview = path->preview;
    preview.output = &image;
    preview.mesh.nodes = meshes[i].device_address;
    preview.mesh.triangles = preview.mesh.nodes + (VkDeviceSize)_node_counts[i] * sizeof(MaterialPreviewMesh::Node);
    preview.mesh.attributes = preview.mesh.triangles + (VkDeviceSize)_triangle_counts[i] * sizeof(MaterialPreviewMesh::Triangle);
    preview.material = p_input.material;
    preview.sample_count = ctx.renderer->dd->physical_device_properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? SAMPLES_DISCRETE : SAMPLES;
    err = ctx.renderer->view_render(view, scene);
    if (err != OK) _retire_image(ctx);
    return err;
}

void MaterialPreviewView::draw(EditorContext& ctx, Guid p_material, PreviewShape p_shape, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p_min, p_max, ui.color.viewport_back, ui.radius.md);
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    if (size.x < 2.0f || size.y < 2.0f || !ctx.renderer || !has_mesh(p_shape)) return;
    _collect(ctx, false);
    if (_ensure(ctx) != Error::OK) return;

    Renderer& r = *ctx.renderer;
    if (const auto it = r.resources.materials.by_guid.find(p_material); it != r.resources.materials.by_guid.end()) it->second.material.for_each_texture([&](Guid g) { r.resources.textures.require(g, TEXTURE_SIZE); });
    const Input input{ r.resources.materials.materials[r.resources.materials.index_of(p_material)], p_shape, (uint32_t)ImMin(size.x, (float)MAX_SIZE), (uint32_t)ImMin(size.y, (float)MAX_SIZE), r.resources.textures.content_version };
    const double now = ImGui::GetTime();
    if (input != _latest) {
        _latest = input;
        _changed_at = now;
    }
    const bool picked = !image.image || p_material != _material || p_shape != _shown.shape;
    const bool settled = !ImGui::IsMouseDown(ImGuiMouseButton_Left) && now - _changed_at >= SETTLE_SECONDS;
    if (picked || (settled && input != _shown)) {
        if (_render(ctx, input) != Error::OK) return;
        _material = p_material;
        _shown = input;
    }

    const VkDescriptorSet set = ctx.imgui->texture_cache.get(image.image_view);
    if (!set) return;
    const float image_width = ImFloor((float)image.extent.width * size.y / (float)image.extent.height);
    const float shown_width = ImMin(size.x, image_width);
    const float inset = ImFloor((size.x - shown_width) * 0.5f);
    const float crop = (1.0f - shown_width / image_width) * 0.5f;
    dl->AddImageRounded((ImTextureID)set, ImVec2(p_min.x + inset, p_min.y), ImVec2(p_min.x + inset + shown_width, p_max.y), ImVec2(crop, 0.0f), ImVec2(1.0f - crop, 1.0f), IM_COL32_WHITE, ui.radius.md);
}

void MaterialPreviewView::destroy(EditorContext& ctx)
{
    if (path) {
        path->destroy_resources();
        delete path;
        path = nullptr;
        view.path = nullptr;
        if (ctx.renderer) ctx.renderer->view_destroy(view);
    }
    scene.shutdown();
    _material = {};
    _shown = {};
    _latest = {};
    if (!ctx.renderer) return;
    _retire_image(ctx);
    for (drivers::DeviceDriverVulkan::Buffer& b : meshes) {
        if (b.buffer) _retired.push_back({ {}, b, 0 });
        b = {};
    }
    ctx.renderer->dd->device_wait_idle();
    _collect(ctx, true);
}

}
