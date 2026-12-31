#pragma once
#include <core/base/error.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/gpu/material.h>
#include <core/scene/scene.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <editor/assets/preview/preview_shapes.h>
#include <imgui.h>
#include <array>
#include <vector>

namespace hh {

struct EditorContext;
struct MaterialPreviewMesh;
struct MaterialPreviewRenderPath;

struct MaterialPreviewView
{
    static constexpr uint32_t SAMPLES = 6;
    static constexpr uint32_t SAMPLES_DISCRETE = 12;
    static constexpr double SETTLE_SECONDS = 0.15;
    static constexpr uint32_t MAX_SIZE = 4096;
    static constexpr uint32_t TEXTURE_SIZE = 1024;

    struct Input {
        GPUMaterial material{};
        PreviewShape shape = PreviewShape::COUNT;
        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t textures = 0;

        bool operator==(const Input& p_other) const;
    };

    struct Retired {
        drivers::DeviceDriverVulkan::Image image;
        drivers::DeviceDriverVulkan::Buffer buffer;
        uint64_t frame = 0;
    };

    RenderView view;
    MaterialPreviewRenderPath* path = nullptr;
    Scene scene;
    std::array<drivers::DeviceDriverVulkan::Buffer, (size_t)PreviewShape::COUNT> meshes;
    drivers::DeviceDriverVulkan::Image image;
    std::vector<Retired> _retired;
    std::array<uint32_t, (size_t)PreviewShape::COUNT> _node_counts = {};
    std::array<uint32_t, (size_t)PreviewShape::COUNT> _triangle_counts = {};
    Guid _material;
    Input _shown;
    Input _latest;
    double _changed_at = 0.0;

    bool has_mesh(PreviewShape p_shape) const { return meshes[(size_t)p_shape].buffer != VK_NULL_HANDLE; }
    Error set_mesh(EditorContext& ctx, PreviewShape p_shape, const MaterialPreviewMesh& p_mesh);
    void draw(EditorContext& ctx, Guid p_material, PreviewShape p_shape, ImVec2 p_min, ImVec2 p_max);
    void destroy(EditorContext& ctx);

    Error _ensure(EditorContext& ctx);
    Error _resize(EditorContext& ctx, uint32_t p_width, uint32_t p_height);
    Error _render(EditorContext& ctx, const Input& p_input);
    void _retire_image(EditorContext& ctx);
    void _collect(EditorContext& ctx, bool p_all);
};

}
