#include <core/rendering/resources/texture_cache.h>
#include <core/assets/asset_common.h>
#include <core/assets/texture.h>
#include <vulkan/vk_enum_string_helper.h>
#include <algorithm>
#include <cstring>
#include <fstream>

namespace hh {

static constexpr size_t NORMAL_DETAIL_BLOCKS = 4096;

static void _bc4_decode(const uint8_t* p_block, float* r_values)
{
    const float a = p_block[0];
    const float b = p_block[1];
    float palette[8] = { a, b };
    if (p_block[0] > p_block[1]) {
        for (int i = 1; i < 7; i++) palette[i + 1] = (a * (7 - i) + b * i) / 7.0f;
    } else {
        for (int i = 1; i < 5; i++) palette[i + 1] = (a * (5 - i) + b * i) / 5.0f;
        palette[6] = 0.0f;
        palette[7] = 255.0f;
    }
    uint64_t bits = 0;
    std::memcpy(&bits, p_block + 2, 6);
    for (int i = 0; i < 16; i++) r_values[i] = palette[(bits >> (3 * i)) & 7u] / 127.5f - 1.0f;
}

static float _normal_detail_bc5(const uint8_t* p_blocks, uint32_t p_width, uint32_t p_height, size_t p_size)
{
    const size_t count = std::min((size_t)((p_width + 3) / 4) * ((p_height + 3) / 4), p_size / 16);
    if (count == 0) return 0.0f;
    const size_t step = std::max<size_t>(count / NORMAL_DETAIL_BLOCKS, 1) | 1;
    float sum = 0.0f;
    size_t texels = 0;
    for (size_t i = 0; i < count; i += step) {
        float x[16], y[16];
        _bc4_decode(p_blocks + i * 16, x);
        _bc4_decode(p_blocks + i * 16 + 8, y);
        for (int k = 0; k < 16; k++) sum += x[k] * x[k] + y[k] * y[k];
        texels += 16;
    }
    return sum / (float)texels;
}

Error TextureCache::initialize(drivers::DeviceDriverVulkan& r_dd)
{
    dd = &r_dd;
    return Error::OK;
}

void TextureCache::shutdown()
{
    clear();
}

void TextureCache::begin_frame(uint64_t p_frame_number, uint32_t p_frame_count)
{
    frame_number = p_frame_number;
    frame_count = p_frame_count;
    for (size_t i = 0; i < _retired.size();) {
        if (frame_number >= _retired[i].frame + frame_count) {
            dd->image_free(_retired[i].image);
            _retired[i] = std::move(_retired.back());
            _retired.pop_back();
        } else {
            ++i;
        }
    }
}

uint32_t TextureCache::load(Guid p_guid, const std::filesystem::path& p_path)
{
    if (auto it = by_guid.find(p_guid); it != by_guid.end()) return it->second;

    std::ifstream f(p_path, std::ios::binary | std::ios::ate);
    if (!f) { log_write("TextureCache: cannot open %s", p_path.string().c_str()); return UINT32_MAX; }

    const std::streamsize file_size = f.tellg();
    f.seekg(0);
    if (file_size < (std::streamsize)(sizeof(AssetHeader) + sizeof(TexturePayloadHeader))) {
        log_write("TextureCache: %s too small", p_path.string().c_str());
        return UINT32_MAX;
    }

    std::vector<uint8_t> bytes((size_t)file_size);
    f.read(reinterpret_cast<char*>(bytes.data()), file_size);
    if (!f) { log_write("TextureCache: read failed %s", p_path.string().c_str()); return UINT32_MAX; }

    AssetHeader ah{};
    std::memcpy(&ah, bytes.data(), sizeof(ah));
    if (ah.magic != BCON_MAGIC || ah.version != ASSET_VERSION || ah.type != AssetType::TEXTURE) {
        log_write("TextureCache: bad asset header %s", p_path.string().c_str());
        return UINT32_MAX;
    }

    TexturePayloadHeader ph{};
    std::memcpy(&ph, bytes.data() + sizeof(ah), sizeof(ph));

    if (ah.payload_size < sizeof(ph)) {
        log_write("TextureCache: payload_size underflow %s", p_path.string().c_str());
        return UINT32_MAX;
    }

    const size_t payload_off = sizeof(ah) + sizeof(ph);
    const size_t blocks_size = (size_t)ah.payload_size - sizeof(ph);
    if (payload_off + blocks_size > bytes.size()) {
        log_write("TextureCache: truncated payload %s", p_path.string().c_str());
        return UINT32_MAX;
    }

    drivers::DeviceDriverVulkan::Image img = dd->image_create_texture_mips((VkFormat)ph.vk_format, ph.width, ph.height, ph.mip_count, bytes.data() + payload_off, (VkDeviceSize)blocks_size, "texture");
    if (img.image == VK_NULL_HANDLE) {
        log_write("TextureCache: upload failed %s", p_path.string().c_str());
        return UINT32_MAX;
    }

    float normal_detail = ph.normal_detail;
    if (normal_detail == 0.0f && (ph.flags & (uint32_t)TextureFlags::NORMAL_MAP) && ph.vk_format == VK_FORMAT_BC5_UNORM_BLOCK) normal_detail = _normal_detail_bc5(bytes.data() + payload_off, ph.width, ph.height, blocks_size);

    uint32_t slot;
    if (!free_slots.empty()) {
        slot = free_slots.back(); free_slots.pop_back();
        slots[slot] = Texture{ p_guid, img, normal_detail };
    } else {
        slot = (uint32_t)slots.size();
        slots.push_back(Texture{ p_guid, img, normal_detail });
    }
    by_guid.emplace(p_guid, slot);
    version++;

    log_write("TextureCache: loaded %s %ux%u %s (mips=%u) slot=%u bindless=%u", p_path.string().c_str(), img.extent.width, img.extent.height, string_VkFormat(img.format), img.mip_levels, slot, img.bindless_sampled);
    return slot;
}

void TextureCache::unload(Guid p_guid)
{
    auto it = by_guid.find(p_guid);
    if (it == by_guid.end()) return;
    const uint32_t slot = it->second;
    _retired.push_back({ frame_number, std::move(slots[slot].image) });
    slots[slot] = Texture{};
    free_slots.push_back(slot);
    by_guid.erase(it);
    version++;
}

void TextureCache::clear()
{
    for (auto& kv : by_guid) dd->image_free(slots[kv.second].image);
    for (Retired& r : _retired) dd->image_free(r.image);
    _retired.clear();
    slots.clear();
    free_slots.clear();
    by_guid.clear();
    version++;
}

}
