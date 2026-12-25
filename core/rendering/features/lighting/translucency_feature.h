#pragma once
#include <core/rendering/features/feature.h>
#include <core/rendering/gpu/material.h>
#include <core/assets/guid.h>
#include <drivers/vulkan/device_driver_vulkan.h>
#include <glm/glm.hpp>
#include <vector>

namespace hh {

struct Mesh;

struct TranslucencyFeature : Feature
{
    static constexpr const char* DEPTH_NAME = "TranslucencyDepth";
    static constexpr const char* LIST_NAME = "TranslucencyList";
    static constexpr const char* INDICES_NAME = "TranslucencyIndices";
    static constexpr const char* MATERIALS_NAME = "TranslucencyMaterials";

    static constexpr uint32_t MAX_ITEMS = 256;
    static constexpr uint32_t MAX_MESHLETS = 32u * 1024;
    static constexpr uint32_t MAX_TRIANGLES = 1024u * 1024;
    static constexpr uint32_t MAX_INDICES = MAX_TRIANGLES * 3u;
    static constexpr uint32_t MAX_PAGES = 4096;
    static constexpr uint32_t DRAW_STRIDE = 20;
    static constexpr uint32_t ITEMS_HEADER = 16;
    static constexpr uint32_t BINS = RASTER_BIN_COUNT;
    static constexpr uint32_t EXPAND_ARGS_OFFSET = 16;
    static constexpr uint32_t DRAWS_OFFSET = 32;
    static constexpr uint32_t LIST_HEADER = DRAWS_OFFSET + BINS * MAX_ITEMS * DRAW_STRIDE + (MAX_ITEMS + MAX_PAGES) * 8u;
    static constexpr uint32_t ITEM_ALL_SLOTS = 1u;
    static constexpr uint32_t ITEM_BINS_SHIFT = 4u;
    static constexpr float MIN_DISTANCE = 0.1f;

    struct Item {
        glm::mat4 model;
        uint32_t mesh;
        uint32_t slot_base;
        uint32_t skin_id;
        uint32_t tint;
        float lod_density;
        float opacity;
        uint32_t flags;
        uint32_t nearest;
    };
    static_assert(sizeof(Item) == 96, "Item must match the GPU TranslucencyItem");

    struct Entry {
        Item item;
        float distance;
        VkRect2D rect;
        uint32_t bins;
        uint32_t rank;
        uint32_t layer;
    };

    struct Batch {
        uint32_t first;
        uint32_t count;
        uint32_t bins;
    };

    struct Preview {
        bool active = false;
        Guid mesh;
        glm::mat4 model = glm::mat4(1.0f);
        float opacity = 0.5f;
    };

    Preview preview;
    bool preview_drawn = false;

    std::vector<Entry> entries;
    std::vector<Batch> batches;
    VkRect2D bounds{};
    bool hiz_frame = false;
    std::vector<drivers::DeviceDriverVulkan::Buffer> item_buffers;
    drivers::DeviceDriverVulkan::Sampler sampler;

    RenderGraph::Pass setup_pass;
    RenderGraph::Pass cull_pass;
    RenderGraph::Pass expand_pass;
    RenderGraph::Pass draw_pass;
    drivers::DeviceDriverVulkan::Pipeline setup_pipe;
    drivers::DeviceDriverVulkan::Pipeline cull_pipe;
    drivers::DeviceDriverVulkan::Pipeline expand_pipe;
    drivers::DeviceDriverVulkan::Pipeline seed_pipe;
    drivers::DeviceDriverVulkan::Pipeline prime_pipes[BINS];
    drivers::DeviceDriverVulkan::Pipeline shade_pipes[2];

    void _create_passes();
    void _add(const Mesh& p_mesh, const Item& p_item, uint32_t p_bins, bool p_cull);
    void _gather();
    void _batch();
    bool _screen_rect(const Mesh& p_mesh, const glm::mat4& p_model, VkRect2D& r_rect) const;

    Error create_resources() override;
    Error create_pipelines() override;
    void destroy_resources() override;
    void build(RenderGraph& g) override;
};

}
