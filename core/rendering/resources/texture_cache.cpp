#include <core/rendering/resources/texture_cache.h>
#include <core/assets/asset_common.h>
#include <core/assets/texture.h>
#include <core/base/console.h>
#include <vulkan/vk_enum_string_helper.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace hh {

using Buffer = drivers::DeviceDriverVulkan::Buffer;
using Image = drivers::DeviceDriverVulkan::Image;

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

uint32_t Texture::mip_for(uint32_t p_size) const
{
    const uint32_t full = full_size();
    uint32_t mip = 0;
    while (mip < tail_mip && (full >> (mip + 1)) >= p_size) mip++;
    return mip;
}

/*******************/
/**** LIFECYCLE ****/
/*******************/

VkDeviceSize TextureCache::_request_bytes() const
{
    return (VkDeviceSize)_slot_of_bindless.size() * sizeof(uint32_t);
}

Error TextureCache::initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count)
{
    using enum Error;
    dd = &r_dd;
    frame_count = p_frame_count ? p_frame_count : 1;
    _slot_of_bindless.assign(std::max(1u, dd->bindless_heap.sampled_alloc.cap), UINT32_MAX);

    requests = dd->buffer_create({ .size = _request_bytes(), .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .name = "texture_requests" });
    ERR_FAIL_COND_V_MSG(!requests.buffer, FAILED, "TextureCache: request buffer allocation failed.");
    request_readback.resize(frame_count);
    request_written.assign(frame_count, 0);
    for (Buffer& b : request_readback) {
        b = dd->buffer_create({ .size = _request_bytes(), .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT, .device_local = false, .host_visible = true, .cpu_read = true, .pool = dd->readback_pool, .name = "texture_requests_readback" });
        ERR_FAIL_COND_V_MSG(!b.buffer, FAILED, "TextureCache: request readback allocation failed.");
    }
    reader.start();
    _register_commands();
    return OK;
}

void TextureCache::_register_commands()
{
    console_register("tex.stream_budget", "[MB] show or set the texture streaming budget", [this](const ConsoleArgs& p_args) {
        if (!p_args.empty()) {
            const double mb = std::strtod(std::string(p_args[0]).c_str(), nullptr);
            if (mb > 0.0) stream_budget = (uint64_t)(mb * 1024.0 * 1024.0);
        }
        log_write("tex.stream_budget = %.1f MB (resident %.1f MB)", (double)stream_budget / (1024.0 * 1024.0), (double)_resident_bytes / (1024.0 * 1024.0));
    });
    console_register("tex.stream_stats", "print the streaming state of every texture", [this](const ConsoleArgs&) {
        for (const auto& [guid, slot] : by_guid) {
            const Texture& t = slots[slot];
            log_write("%s: mip %u of %u (%ux%u of %ux%u), target mip %u%s%s", t.path.filename().string().c_str(), t.base_mip, t.mip_count, t.image.extent.width, t.image.extent.height, t.extent.width, t.extent.height, _target(t, _bias), t.loading ? ", loading" : "", t.failed ? ", failed" : "");
        }
        const StreamStats& st = stream_stats;
        log_write("textures: %.1f / %.1f MB resident, %.1f MB on disk, %u of %u at full size, in flight %u, waiting %u, failed %u, mip bias %u", (double)st.resident_bytes / (1024.0 * 1024.0), (double)st.budget_bytes / (1024.0 * 1024.0), (double)st.total_bytes / (1024.0 * 1024.0), st.full, st.textures, st.in_flight, st.waiting, st.failed, _bias);
    });
    console_register("tex.stream_flush", "drop every texture to its smallest mips", [this](const ConsoleArgs&) { _flush = true; });
}

void TextureCache::shutdown()
{
    console_unregister("tex.stream_budget");
    console_unregister("tex.stream_stats");
    console_unregister("tex.stream_flush");
    clear();
    reader.stop();
    dd->buffer_free(requests);
    for (Buffer& b : request_readback) dd->buffer_free(b);
    request_readback.clear();
    request_written.clear();
}

void TextureCache::begin_frame(uint64_t p_frame_number, uint32_t p_slot)
{
    frame_number = p_frame_number;
    current_slot = p_slot;
    stream_stats.loads = 0;
    stream_stats.drops = 0;
    _read_requests();
    _collect();
    _take_results();
    _schedule();
}

void TextureCache::_collect()
{
    for (size_t i = 0; i < _retired.size();) {
        if (frame_number >= _retired[i].frame + frame_count) {
            dd->image_free(_retired[i].image);
            dd->buffer_free(_retired[i].staging);
            _retired[i] = std::move(_retired.back());
            _retired.pop_back();
        } else {
            ++i;
        }
    }
}

void TextureCache::_retire_image(Image& r_image)
{
    if (!r_image.image) return;
    if (on_view_retired) on_view_retired(r_image.image_view);
    _retired.push_back({ frame_number, std::move(r_image), {} });
    r_image = {};
}

/**************/
/**** LOAD ****/
/**************/

uint32_t TextureCache::load(Guid p_guid, const std::filesystem::path& p_path)
{
    if (auto it = by_guid.find(p_guid); it != by_guid.end()) return it->second;

    const auto fail = [&](const char* p_why) { log_write("TextureCache: %s: %s", p_path.string().c_str(), p_why); return UINT32_MAX; };

    std::ifstream f(p_path, std::ios::binary | std::ios::ate);
    if (!f) return fail("cannot open");
    const uint64_t file_size = (uint64_t)f.tellg();
    f.seekg(0);

    AssetHeader ah{};
    TexturePayloadHeader ph{};
    if (file_size < sizeof(ah) + sizeof(ph)) return fail("too small");
    f.read(reinterpret_cast<char*>(&ah), sizeof(ah));
    f.read(reinterpret_cast<char*>(&ph), sizeof(ph));
    if (!f) return fail("read failed");
    if (ah.magic != BCON_MAGIC || ah.version != ASSET_VERSION || ah.type != AssetType::TEXTURE) return fail("bad asset header");
    if (ah.payload_size < sizeof(ph)) return fail("payload_size underflow");
    const uint64_t payload_end = sizeof(ah) + (uint64_t)ah.payload_size;
    if (payload_end > file_size) return fail("truncated payload");

    Texture t;
    t.guid = p_guid;
    t.path = p_path;
    t.extent = { ph.width, ph.height };
    t.mip_count = std::max(ph.mip_count, 1u);
    t.image.format = (VkFormat)ph.vk_format;
    if (!ph.width || !ph.height || t.mip_count > Texture::MAX_MIPS) return fail("bad size");

    uint64_t offset = sizeof(ah) + sizeof(ph);
    for (uint32_t m = 0; m < t.mip_count; ++m) {
        t.mip_offsets[m] = offset;
        offset += drivers::DeviceDriverVulkan::texture_mip_bytes(t.image.format, std::max(ph.width >> m, 1u), std::max(ph.height >> m, 1u));
    }
    t.data_end = offset;
    if (t.data_end > payload_end) return fail("smaller than its mip chain");
    while (t.tail_mip + 1 < t.mip_count && (t.full_size() >> t.tail_mip) > TAIL_SIZE) t.tail_mip++;

    t.normal_detail = ph.normal_detail;
    if (t.normal_detail == 0.0f && (ph.flags & (uint32_t)TextureFlags::NORMAL_MAP) && ph.vk_format == VK_FORMAT_BC5_UNORM_BLOCK) {
        std::vector<uint8_t> top((size_t)((t.mip_count > 1 ? t.mip_offsets[1] : t.data_end) - t.mip_offsets[0]));
        f.read(reinterpret_cast<char*>(top.data()), (std::streamsize)top.size());
        if (!f) return fail("read failed");
        t.normal_detail = _normal_detail_bc5(top.data(), ph.width, ph.height, top.size());
    }

    const uint64_t bytes = t.bytes_from(t.tail_mip);
    Buffer staging = _create_staging(bytes);
    if (!staging.mapped) {
        dd->buffer_free(staging);
        return fail("staging allocation failed");
    }
    f.seekg((std::streamoff)t.mip_offsets[t.tail_mip]);
    f.read(reinterpret_cast<char*>(staging.mapped), (std::streamsize)bytes);
    Image image = f ? _create_image(t, t.tail_mip) : Image{};
    if (!image.image) {
        dd->buffer_free(staging);
        return fail("upload failed");
    }
    dd->buffer_flush(staging, 0, bytes);
    _queue_upload(t, image, t.tail_mip, staging);

    t.image = image;
    t.base_mip = t.tail_mip;
    t.generation = ++_generation;
    t.last_used = frame_number;
    _resident_bytes += bytes;

    uint32_t slot;
    if (!free_slots.empty()) {
        slot = free_slots.back();
        free_slots.pop_back();
        slots[slot] = std::move(t);
    } else {
        slot = (uint32_t)slots.size();
        slots.push_back(std::move(t));
    }
    _slot_of_bindless[image.bindless_sampled] = slot;
    by_guid.emplace(p_guid, slot);
    version++;
    content_version++;

    log_write("TextureCache: loaded %s %ux%u %s (mips=%u, resident from %u) slot=%u", p_path.string().c_str(), ph.width, ph.height, string_VkFormat(image.format), slots[slot].mip_count, slots[slot].base_mip, slot);
    return slot;
}

void TextureCache::unload(Guid p_guid)
{
    auto it = by_guid.find(p_guid);
    if (it == by_guid.end()) return;
    const uint32_t slot = it->second;
    Texture& t = slots[slot];
    _resident_bytes -= t.bytes_from(t.base_mip);
    _retire_image(t.image);
    for (uint32_t& s : _slot_of_bindless) if (s == slot) s = UINT32_MAX;
    t = Texture{};
    free_slots.push_back(slot);
    by_guid.erase(it);
    version++;
    content_version++;
}

void TextureCache::clear()
{
    reader.cancel_all();
    for (Load& l : _loads) dd->buffer_free(l.staging);
    for (Upload& u : _uploads) dd->buffer_free(u.staging);
    for (auto& kv : by_guid) dd->image_free(slots[kv.second].image);
    for (Retired& r : _retired) {
        dd->image_free(r.image);
        dd->buffer_free(r.staging);
    }
    _loads.clear();
    _uploads.clear();
    _retired.clear();
    slots.clear();
    free_slots.clear();
    by_guid.clear();
    std::fill(_slot_of_bindless.begin(), _slot_of_bindless.end(), UINT32_MAX);
    std::fill(request_written.begin(), request_written.end(), (uint8_t)0);
    _resident_bytes = 0;
    _loading_bytes = 0;
    _bias = 0;
    stream_stats = {};
    version++;
    content_version++;
}

/****************/
/**** DEMAND ****/
/****************/

void TextureCache::require(Guid p_guid, uint32_t p_size, uint32_t p_frames)
{
    auto it = by_guid.find(p_guid);
    if (it == by_guid.end()) return;
    Texture& t = slots[it->second];
    const uint32_t size = std::max(p_size, 1u);
    t.required_size = _required(t) ? std::max(t.required_size, size) : size;
    t.required_until = std::max(t.required_until, frame_number + p_frames);
}

bool TextureCache::settled(Guid p_guid) const
{
    const Texture* t = get(p_guid);
    if (!t || t->failed) return true;
    return !_required(*t) || t->base_mip <= t->mip_for(t->required_size);
}

void TextureCache::reset_floors()
{
    for (Texture& t : slots) t.floor_size = 0;
}

void TextureCache::raise_floor(Guid p_guid, uint32_t p_size)
{
    auto it = by_guid.find(p_guid);
    if (it != by_guid.end()) slots[it->second].floor_size = std::max(slots[it->second].floor_size, p_size);
}

uint32_t TextureCache::_target(const Texture& p_texture, uint32_t p_bias) const
{
    uint32_t size = std::max(p_texture.seen, p_texture.seen_before) >> p_bias;
    size = std::max(size, p_texture.floor_size);
    if (_required(p_texture)) size = std::max(size, p_texture.required_size);
    return size ? p_texture.mip_for(size) : p_texture.tail_mip;
}

void TextureCache::_read_requests()
{
    if (frame_number % SEEN_WINDOW_FRAMES == 0) {
        for (Texture& t : slots) {
            t.seen_before = t.seen;
            t.seen = 0;
        }
    }
    if (current_slot >= request_written.size() || !request_written[current_slot]) return;
    request_written[current_slot] = 0;
    Buffer& rb = request_readback[current_slot];
    dd->buffer_invalidate(rb, 0, _request_bytes());
    const uint32_t* sizes = reinterpret_cast<const uint32_t*>(rb.mapped);
    if (!sizes) return;
    const uint32_t count = std::min((uint32_t)_slot_of_bindless.size(), dd->bindless_heap.sampled_alloc.high_water);
    const uint32_t* owners = _slot_of_bindless.data();
    for (uint32_t i = 0; i < count; ++i) {
        if (owners[i] == UINT32_MAX || !sizes[i]) continue;
        Texture& t = slots[owners[i]];
        t.seen = std::max(t.seen, sizes[i]);
        t.last_used = frame_number;
    }
}

/*******************/
/**** STREAMING ****/
/*******************/

Buffer TextureCache::_create_staging(uint64_t p_bytes)
{
    return dd->buffer_create({ .size = p_bytes, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .device_local = false, .host_visible = true, .pool = dd->upload_pool, .name = "texture_stream_staging" });
}

Image TextureCache::_create_image(const Texture& p_texture, uint32_t p_mip)
{
    drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
    ci.format = p_texture.image.format;
    ci.mip_levels = p_texture.mip_count - p_mip;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.pool = dd->image_texture_pool;
    ci.name = "texture";
    Image image = dd->image_create_dedicated(ci, { std::max(p_texture.extent.width >> p_mip, 1u), std::max(p_texture.extent.height >> p_mip, 1u) });
    image.state.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image.state.stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    image.state.access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    return image;
}

void TextureCache::_queue_upload(const Texture& p_texture, const Image& p_image, uint32_t p_mip, const Buffer& p_staging)
{
    Upload u;
    u.image = p_image.image;
    u.staging = p_staging;
    u.mip_count = p_image.mip_levels;
    u.extent = p_image.extent;
    for (uint32_t m = 0; m < u.mip_count; ++m) u.offsets[m] = p_texture.mip_offsets[p_mip + m] - p_texture.mip_offsets[p_mip];
    _uploads.push_back(u);
}

void TextureCache::_swap(uint32_t p_slot, const Image& p_image, uint32_t p_mip)
{
    Texture& t = slots[p_slot];
    _resident_bytes += t.bytes_from(p_mip);
    _resident_bytes -= t.bytes_from(t.base_mip);
    _retire_image(t.image);
    t.image = p_image;
    t.base_mip = p_mip;
    _slot_of_bindless[p_image.bindless_sampled] = p_slot;
    version++;
}

void TextureCache::_take_results()
{
    _results.clear();
    reader.drain(_results);
    for (const TextureReader::Result& r : _results) {
        for (Load& l : _loads) {
            if (l.id != r.id) continue;
            l.ready = true;
            l.ok = r.ok;
        }
    }

    uint64_t uploaded = 0;
    for (size_t i = 0; i < _loads.size();) {
        Load& l = _loads[i];
        if (!l.ready || (uploaded && uploaded + l.staging.size > UPLOAD_BYTES_PER_FRAME)) {
            ++i;
            continue;
        }
        Texture* t = l.slot < slots.size() && slots[l.slot].generation == l.generation ? &slots[l.slot] : nullptr;
        Image image;
        if (t && l.ok) image = _create_image(*t, l.mip);
        if (image.image) {
            dd->buffer_flush(l.staging, 0, l.staging.size);
            _queue_upload(*t, image, l.mip, l.staging);
            _swap(l.slot, image, l.mip);
            uploaded += l.staging.size;
            stream_stats.loads++;
        } else {
            dd->buffer_free(l.staging);
            if (t) {
                t->failed = true;
                log_write("TextureCache: %s: streaming mip %u failed", t->path.string().c_str(), l.mip);
            }
        }
        if (t) t->loading = false;
        _loading_bytes -= l.bytes;
        _loads.erase(_loads.begin() + (ptrdiff_t)i);
    }
}

void TextureCache::_update_bias()
{
    const auto demand = [&](uint32_t p_bias) {
        uint64_t bytes = 0;
        for (const auto& [guid, slot] : by_guid) bytes += slots[slot].bytes_from(_target(slots[slot], p_bias));
        return bytes;
    };
    if (_bias < MAX_BIAS && demand(_bias) > stream_budget) _bias++;
    else if (_bias > 0 && (double)demand(_bias - 1) <= (double)stream_budget * BIAS_RELAX) _bias--;
}

bool TextureCache::_drop(uint32_t p_slot, uint32_t p_mip)
{
    const Texture& t = slots[p_slot];
    if (t.loading || p_mip <= t.base_mip) return false;
    const Image image = _create_image(t, p_mip);
    if (!image.image) return false;
    Upload u;
    u.image = image.image;
    u.source = t.image.image;
    u.source_mip = p_mip - t.base_mip;
    u.mip_count = image.mip_levels;
    u.extent = image.extent;
    _uploads.push_back(u);
    _swap(p_slot, image, p_mip);
    stream_stats.drops++;
    return true;
}

bool TextureCache::_make_room(uint64_t p_bytes)
{
    while (_resident_bytes + _loading_bytes + p_bytes > stream_budget) {
        if (_victims.empty() || stream_stats.drops >= MAX_DROPS_PER_FRAME) return false;
        const uint32_t slot = _victims.back();
        _victims.pop_back();
        _drop(slot, _target(slots[slot], _bias));
    }
    return true;
}

bool TextureCache::_issue(const Wanted& p_wanted)
{
    Texture& t = slots[p_wanted.slot];
    const uint64_t size = t.bytes_from(p_wanted.mip);
    Buffer staging = _create_staging(size);
    if (!staging.mapped) {
        dd->buffer_free(staging);
        return false;
    }
    Load l;
    l.id = ++_load_id;
    l.slot = p_wanted.slot;
    l.generation = t.generation;
    l.mip = p_wanted.mip;
    l.bytes = size - t.bytes_from(t.base_mip);
    l.staging = staging;
    t.loading = true;
    _loading_bytes += l.bytes;
    _loads.push_back(l);
    reader.submit({ l.id, t.path, t.mip_offsets[p_wanted.mip], size, staging.mapped });
    return true;
}

void TextureCache::_schedule()
{
    if (_flush) {
        _flush = false;
        for (const auto& [guid, slot] : by_guid) {
            slots[slot].seen = slots[slot].seen_before = 0;
            _drop(slot, slots[slot].tail_mip);
        }
    }
    _update_bias();

    StreamStats& st = stream_stats;
    st.textures = (uint32_t)by_guid.size();
    st.full = st.failed = 0;
    st.total_bytes = 0;
    _wanted.clear();
    _victims.clear();
    for (const auto& [guid, slot] : by_guid) {
        const Texture& t = slots[slot];
        st.total_bytes += t.bytes_from(0);
        if (t.base_mip == 0) st.full++;
        if (t.failed) st.failed++;
        if (t.loading) continue;
        const uint32_t target = _target(t, _bias);
        if (target > t.base_mip) _victims.push_back(slot);
        else if (target < t.base_mip && !t.failed) _wanted.push_back({ slot, target, _required(t) });
    }
    std::sort(_victims.begin(), _victims.end(), [&](uint32_t p_a, uint32_t p_b) { return slots[p_a].last_used > slots[p_b].last_used; });
    std::sort(_wanted.begin(), _wanted.end(), [&](const Wanted& p_a, const Wanted& p_b) {
        if (p_a.required != p_b.required) return p_a.required;
        const uint32_t a = slots[p_a.slot].base_mip - p_a.mip;
        const uint32_t b = slots[p_b.slot].base_mip - p_b.mip;
        return a != b ? a > b : p_a.slot < p_b.slot;
    });

    _make_room(0);
    uint32_t issued = 0;
    for (const Wanted& w : _wanted) {
        if (_loads.size() >= MAX_LOADS) break;
        const uint64_t cost = slots[w.slot].bytes_from(w.mip) - slots[w.slot].bytes_from(slots[w.slot].base_mip);
        if (!_loads.empty() && _loading_bytes + cost > MAX_LOADING_BYTES) break;
        if (!_make_room(cost) && !w.required) continue;
        if (_issue(w)) issued++;
    }
    st.waiting = (uint32_t)_wanted.size() - issued;
    st.in_flight = (uint32_t)_loads.size();
    st.resident_bytes = _resident_bytes;
    st.budget_bytes = stream_budget;
}

/****************/
/**** RECORD ****/
/****************/

static void _image_barrier(VkCommandBuffer p_cmd, VkImage p_image, VkImageLayout p_from, VkImageLayout p_to, VkPipelineStageFlags2 p_src_stage, VkAccessFlags2 p_src_access, VkPipelineStageFlags2 p_dst_stage, VkAccessFlags2 p_dst_access)
{
    VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
    b.srcStageMask = p_src_stage;
    b.srcAccessMask = p_src_access;
    b.dstStageMask = p_dst_stage;
    b.dstAccessMask = p_dst_access;
    b.oldLayout = p_from;
    b.newLayout = p_to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = p_image;
    b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1 };
    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(p_cmd, &dep);
}

void TextureCache::record_begin(VkCommandBuffer p_cmd)
{
    static constexpr VkImageLayout READ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    static constexpr VkImageLayout SRC = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    static constexpr VkImageLayout DST = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    static constexpr VkPipelineStageFlags2 ALL = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    static constexpr VkPipelineStageFlags2 COPY = VK_PIPELINE_STAGE_2_COPY_BIT;

    for (const Upload& u : _uploads) {
        _image_barrier(p_cmd, u.image, VK_IMAGE_LAYOUT_UNDEFINED, DST, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0, COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        if (u.source) {
            _image_barrier(p_cmd, u.source, READ, SRC, ALL, 0, COPY, VK_ACCESS_2_TRANSFER_READ_BIT);
            VkImageCopy regions[Texture::MAX_MIPS] = {};
            for (uint32_t m = 0; m < u.mip_count; ++m) {
                regions[m].srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, u.source_mip + m, 0, 1 };
                regions[m].dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 };
                regions[m].extent = { std::max(u.extent.width >> m, 1u), std::max(u.extent.height >> m, 1u), 1 };
            }
            vkCmdCopyImage(p_cmd, u.source, SRC, u.image, DST, u.mip_count, regions);
            _image_barrier(p_cmd, u.source, SRC, READ, COPY, 0, ALL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        } else {
            VkBufferImageCopy regions[Texture::MAX_MIPS] = {};
            for (uint32_t m = 0; m < u.mip_count; ++m) {
                regions[m].bufferOffset = u.offsets[m];
                regions[m].imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 };
                regions[m].imageExtent = { std::max(u.extent.width >> m, 1u), std::max(u.extent.height >> m, 1u), 1 };
            }
            vkCmdCopyBufferToImage(p_cmd, u.staging.buffer, u.image, DST, u.mip_count, regions);
            _retired.push_back({ frame_number, {}, u.staging });
        }
        _image_barrier(p_cmd, u.image, DST, READ, COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT, ALL, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    _uploads.clear();

    VkMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &mb;
    mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    mb.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier2(p_cmd, &dep);
    vkCmdFillBuffer(p_cmd, requests.buffer, 0, _request_bytes(), 0);
    mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    vkCmdPipelineBarrier2(p_cmd, &dep);
}

void TextureCache::record_end(VkCommandBuffer p_cmd)
{
    if (current_slot >= request_readback.size()) return;

    VkMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &mb;
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    mb.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier2(p_cmd, &dep);

    const VkBufferCopy region{ 0, 0, _request_bytes() };
    vkCmdCopyBuffer(p_cmd, requests.buffer, request_readback[current_slot].buffer, 1, &region);

    mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    vkCmdPipelineBarrier2(p_cmd, &dep);
    request_written[current_slot] = 1;
}

}
