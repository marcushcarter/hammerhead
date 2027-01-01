#pragma once
#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/terrain/terrain_source.h>
#include <core/rendering/gpu/camera.h>
#include <core/rendering/gpu/terrain.h>
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <atomic>
#include <filesystem>
#include <memory>
#include <unordered_map>
#include <vector>

namespace hh {

struct TerrainCache
{
    static constexpr uint32_t FINE_SLOT_SAMPLES = terrain_lod_samples(0) * terrain_lod_samples(0);
    static constexpr uint32_t SMALL_SLOT_SAMPLES = terrain_lod_samples(1) * terrain_lod_samples(1);
    static constexpr uint32_t FINE_SLOT_WORDS = (FINE_SLOT_SAMPLES + 1) / 2;
    static constexpr uint32_t SMALL_SLOT_WORDS = (SMALL_SLOT_SAMPLES + 1) / 2;
    static constexpr uint32_t COARSE_SLOT_SAMPLES = terrain_coarse_samples();
    static constexpr uint32_t COARSE_SLOT_WORDS = COARSE_SLOT_SAMPLES / 2;
    static constexpr uint32_t COARSE_UPLOAD_TILES = 512;
    static constexpr int32_t GROUND_EXTENT = 32768;
    static constexpr float FLAT_PATCH_PAD = 0.05f;
    static constexpr uint32_t STREAMED_LODS = TERRAIN_COARSE_LEVEL;
    static constexpr uint32_t MAX_INFLIGHT = 8;
    static constexpr VkDeviceSize UPLOAD_BUDGET = 8u * 1024 * 1024;
    static constexpr float LOD_RANGE_SCALE = 4.0f;
    static constexpr float MORPH_START = 0.7f;
    static constexpr float PREFETCH_SCALE = 1.3f;

    struct Tile {
        uint32_t lod = TERRAIN_LOD_NONE;
        uint32_t slot = TERRAIN_LOD_NONE;
        uint32_t desired = TERRAIN_LOD_NONE;
        uint32_t loading = TERRAIN_LOD_NONE;
        float distance = 0.0f;
    };

    struct Request {
        uint32_t tile = 0;
        uint32_t lod = 0;
        std::vector<uint16_t> samples;
        std::vector<uint32_t> grads;
        std::atomic<bool> done{ false };
        bool ok = false;
    };

    struct Retired {
        uint64_t frame;
        uint32_t slot;
    };

    struct Upload {
        VkDeviceSize src;
        VkDeviceSize dst;
        VkDeviceSize size;
    };

    drivers::DeviceDriverVulkan* dd = nullptr;
    uint32_t frame_count = 1;
    std::unordered_map<uint64_t, std::filesystem::path> paths;

    Guid guid;
    Guid _requested;
    TerrainSource source;
    std::vector<Tile> tiles;
    float ranges[TERRAIN_LEVELS] = {};
    uint32_t coarse_next = 0;
    float ground = 0.0f;
    std::vector<uint8_t> occupied[TERRAIN_LEVELS];
    std::vector<uint32_t> free_fine;
    std::vector<uint32_t> free_small;
    std::vector<Retired> retired;
    std::vector<std::shared_ptr<Request>> inflight;
    std::vector<std::shared_ptr<Request>> ready;
    std::vector<Upload> uploads;
    std::vector<TerrainPatch> patches;
    std::vector<TerrainTileGpu> tile_table;
    std::vector<uint32_t> _order;
    uint64_t signature = 0;
    uint64_t _activations = 0;
    float height_lo = 0.0f;
    float height_hi = 0.0f;
    uint32_t patch_count = 0;
    VkDeviceSize upload_used = 0;
    uint32_t upload_slot = 0;
    bool frame_active = false;
    const void* owner = nullptr;
    bool freeze = false;
    float lod_range_scale = LOD_RANGE_SCALE;
    bool frozen = false;
    vec3 frozen_camera = vec3(0.0f);
    uint32_t frozen_count = 0;

    static constexpr uint32_t TRACE_LEAF_LEVEL = TERRAIN_LOD_COUNT - 1;

    drivers::DeviceDriverVulkan::Buffer heights;
    VkDeviceSize grads_words = 0;
    drivers::DeviceDriverVulkan::Buffer bounds;
    std::vector<drivers::DeviceDriverVulkan::Buffer> staging;
    std::vector<drivers::DeviceDriverVulkan::Buffer> patch_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> tile_buffers;
    std::vector<drivers::DeviceDriverVulkan::Buffer> uniform_buffers;
    TerrainUniform _uniform{};
    drivers::DeviceDriverVulkan::Buffer quarter_indices;

    Error initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count);
    void shutdown();
    void clear();

    void register_path(Guid p_guid, const std::filesystem::path& p_path);

    void update(Guid p_terrain, bool p_enabled, float p_ground, const CameraUniform& p_camera, uint64_t p_frame_number, uint32_t p_slot);
    bool active() const { return frame_active && patch_count > 0; }
    bool coarse_ready() const { return coarse_next >= source.tile_count(); }

    void _compute_ranges();
    void _activate(Guid p_terrain);
    void _deactivate();
    void _upload_bounds();
    void _upload_coarse();
    void _update_ground(float p_ground);
    void _build_occupancy();
    bool _occupied(uint32_t p_level, int32_t p_x, int32_t p_z) const;
    void _plan_streaming(const vec3& p_camera);
    void _receive(uint64_t p_frame_number);
    bool _alloc_slot(uint32_t p_lod, uint64_t p_frame_number, uint32_t& r_slot);
    void _release_slot(uint32_t p_slot, uint64_t p_frame_number);
    bool _stage(const void* p_data, VkDeviceSize p_bytes, VkDeviceSize p_dst);
    static void _build_grads(const uint16_t* p_heights, uint32_t p_w, uint32_t p_h, uint32_t* r_grads);
    void _select(const vec3& p_camera);
    bool _select_node(const vec3& p_camera, uint32_t p_tile, uint32_t p_level, int32_t p_x, int32_t p_z, bool p_root);
    void _emit(uint32_t p_tile, uint32_t p_level, int32_t p_x, int32_t p_z, uint32_t p_quarter, float p_height_lo, float p_height_hi);
    void _node_box(uint32_t p_tile, uint32_t p_level, int32_t p_x, int32_t p_z, vec3& r_min, vec3& r_max) const;
    VkDeviceSize _slot_word(uint32_t p_slot) const;
};

}
