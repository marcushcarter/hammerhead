#pragma once
#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <core/rendering/resources/texture_reader.h>
#include <array>
#include <vector>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <filesystem>

namespace hh {

struct Texture
{
    static constexpr uint32_t MAX_MIPS = 16;

    Guid guid;
    drivers::DeviceDriverVulkan::Image image;
    float normal_detail = 0.0f;
    VkExtent2D extent = {};
    uint32_t mip_count = 1;
    uint32_t base_mip = 0;
    uint32_t tail_mip = 0;

    std::filesystem::path path;
    std::array<uint64_t, MAX_MIPS> mip_offsets = {};
    uint64_t data_end = 0;
    uint32_t generation = 0;
    bool loading = false;
    bool failed = false;

    uint32_t seen = 0;
    uint32_t seen_before = 0;
    uint64_t last_used = 0;
    uint32_t floor_size = 0;
    uint32_t required_size = 0;
    uint64_t required_until = 0;

    uint32_t full_size() const { return extent.width > extent.height ? extent.width : extent.height; }
    uint64_t bytes_from(uint32_t p_mip) const { return data_end - mip_offsets[p_mip]; }
    uint32_t mip_for(uint32_t p_size) const;
};

struct TextureCache
{
    static constexpr uint32_t TAIL_SIZE = 128;
    static constexpr uint32_t MASK_SIZE = 512;
    static constexpr uint32_t SEEN_WINDOW_FRAMES = 64;
    static constexpr uint32_t MAX_BIAS = 8;
    static constexpr float BIAS_RELAX = 0.9f;
    static constexpr uint32_t MAX_LOADS = 8;
    static constexpr uint32_t MAX_DROPS_PER_FRAME = 16;
    static constexpr uint64_t MAX_LOADING_BYTES = 64ull * 1024 * 1024;
    static constexpr uint64_t UPLOAD_BYTES_PER_FRAME = 24ull * 1024 * 1024;
    static constexpr uint64_t DEFAULT_BUDGET = 512ull * 1024 * 1024;

    struct Retired {
        uint64_t frame = 0;
        drivers::DeviceDriverVulkan::Image image;
        drivers::DeviceDriverVulkan::Buffer staging;
    };

    struct Load {
        uint32_t id = 0;
        uint32_t slot = 0;
        uint32_t generation = 0;
        uint32_t mip = 0;
        uint64_t bytes = 0;
        bool ready = false;
        bool ok = false;
        drivers::DeviceDriverVulkan::Buffer staging;
    };

    struct Upload {
        VkImage image = VK_NULL_HANDLE;
        VkImage source = VK_NULL_HANDLE;
        drivers::DeviceDriverVulkan::Buffer staging;
        uint32_t source_mip = 0;
        uint32_t mip_count = 0;
        VkExtent2D extent = {};
        std::array<uint64_t, Texture::MAX_MIPS> offsets = {};
    };

    struct Wanted {
        uint32_t slot = 0;
        uint32_t mip = 0;
        bool required = false;
    };

    struct StreamStats {
        uint32_t textures = 0;
        uint32_t full = 0;
        uint32_t in_flight = 0;
        uint32_t waiting = 0;
        uint32_t loads = 0;
        uint32_t drops = 0;
        uint32_t failed = 0;
        uint64_t resident_bytes = 0;
        uint64_t total_bytes = 0;
        uint64_t budget_bytes = 0;
    };

    drivers::DeviceDriverVulkan* dd = nullptr;
    uint32_t frame_count = 1;
    uint64_t frame_number = 0;
    uint32_t current_slot = 0;
    uint64_t version = 0;
    uint64_t content_version = 0;

    std::vector<Texture> slots;
    std::vector<uint32_t> free_slots;
    std::vector<Retired> _retired;
    std::unordered_map<Guid, uint32_t> by_guid;
    std::function<void(VkImageView)> on_view_retired;

    uint64_t stream_budget = DEFAULT_BUDGET;
    uint64_t _resident_bytes = 0;
    uint64_t _loading_bytes = 0;
    uint32_t _bias = 0;
    uint32_t _generation = 0;
    uint32_t _load_id = 0;
    bool _flush = false;
    TextureReader reader;
    std::vector<TextureReader::Result> _results;
    std::vector<Load> _loads;
    std::vector<Upload> _uploads;
    std::vector<Wanted> _wanted;
    std::vector<uint32_t> _victims;
    std::vector<uint32_t> _slot_of_bindless;
    StreamStats stream_stats;

    drivers::DeviceDriverVulkan::Buffer requests;
    std::vector<drivers::DeviceDriverVulkan::Buffer> request_readback;
    std::vector<uint8_t> request_written;

    Error initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count);
    void shutdown();
    void begin_frame(uint64_t p_frame_number, uint32_t p_slot);
    void record_begin(VkCommandBuffer p_cmd);
    void record_end(VkCommandBuffer p_cmd);

    uint32_t load(Guid p_guid, const std::filesystem::path& p_path);
    void unload(Guid p_guid);
    void clear();

    void require(Guid p_guid, uint32_t p_size = UINT32_MAX, uint32_t p_frames = 8);
    bool settled(Guid p_guid) const;
    void reset_floors();
    void raise_floor(Guid p_guid, uint32_t p_size);

    VkDeviceSize _request_bytes() const;
    void _register_commands();
    drivers::DeviceDriverVulkan::Buffer _create_staging(uint64_t p_bytes);
    drivers::DeviceDriverVulkan::Image _create_image(const Texture& p_texture, uint32_t p_mip);
    void _queue_upload(const Texture& p_texture, const drivers::DeviceDriverVulkan::Image& p_image, uint32_t p_mip, const drivers::DeviceDriverVulkan::Buffer& p_staging);
    void _swap(uint32_t p_slot, const drivers::DeviceDriverVulkan::Image& p_image, uint32_t p_mip);
    void _retire_image(drivers::DeviceDriverVulkan::Image& r_image);
    void _collect();
    void _read_requests();
    void _take_results();
    void _schedule();
    bool _issue(const Wanted& p_wanted);
    bool _drop(uint32_t p_slot, uint32_t p_mip);
    bool _make_room(uint64_t p_bytes);
    void _update_bias();
    uint32_t _target(const Texture& p_texture, uint32_t p_bias) const;
    bool _required(const Texture& p_texture) const { return p_texture.required_size != 0 && p_texture.required_until >= frame_number; }

    const Texture* get(Guid p_guid) const {
        auto it = by_guid.find(p_guid);
        return it == by_guid.end() ? nullptr : &slots[it->second];
    }

    float normal_detail_of(Guid p_guid) const {
        const Texture* t = get(p_guid);
        return t ? t->normal_detail : 0.0f;
    }

    uint32_t bindless_of(Guid p_guid) const {
        const Texture* t = get(p_guid);
        return t ? t->image.bindless_sampled : UINT32_MAX;
    }
};

}
