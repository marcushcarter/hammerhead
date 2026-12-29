#include <core/rendering/resources/material_cache.h>
#include <core/rendering/gpu/instance.h>
#include <core/rendering/resources/texture_cache.h>

namespace hh {

using Buffer = drivers::DeviceDriverVulkan::Buffer;

Error MaterialCache::initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count)
{
    using enum Error;
    dd = &r_dd;
    frame_count = p_frame_count ? p_frame_count : 1;
    slot_buffers.resize(frame_count);
    _uploaded_version.assign(frame_count, UINT64_MAX);
    materials.assign(1, default_material());
    bins.assign(1, (uint8_t)RASTER_BIN_OPAQUE);
    return _grow(INITIAL_CAPACITY);
}

void MaterialCache::shutdown()
{
    for (Buffer& b : slot_buffers) dd->buffer_free(b);
    for (Retired& r : _retired) dd->buffer_free(r.buffer);
    slot_buffers.clear();
    _retired.clear();
    _uploaded_version.clear();
    by_guid.clear();
    materials.clear();
    bins.clear();
    free_slots.clear();
    capacity = 0;
}

void MaterialCache::begin_frame(uint64_t p_frame_number)
{
    frame_number = p_frame_number;
    for (size_t i = 0; i < _retired.size();) {
        if (frame_number >= _retired[i].frame + frame_count) {
            dd->buffer_free(_retired[i].buffer);
            _retired[i] = std::move(_retired.back());
            _retired.pop_back();
        } else {
            ++i;
        }
    }
}

Error MaterialCache::load(const std::filesystem::path& p_path)
{
    using enum Error;
    Material m;
    if (m.load(p_path) != OK) return FAILED;
    return set(m);
}

void MaterialCache::unload(Guid p_guid)
{
    auto it = by_guid.find(p_guid);
    if (it == by_guid.end()) return;
    free_slots.push_back(it->second.index);
    _set_bin(it->second.index, (uint8_t)RASTER_BIN_OPAQUE);
    by_guid.erase(it);
    layout_version++;
    content_version++;
}

Error MaterialCache::set(const Material& p_material)
{
    using enum Error;
    const Material& m = p_material;
    if (!m.guid.valid()) return FAILED;

    auto it = by_guid.find(m.guid);
    if (it != by_guid.end()) {
        it->second.material = m;
        _set_bin(it->second.index, _bin(m));
    } else {
        uint32_t index;
        if (!free_slots.empty()) {
            index = free_slots.back();
            free_slots.pop_back();
        } else {
            index = (uint32_t)materials.size();
            materials.push_back(default_material());
            bins.push_back((uint8_t)RASTER_BIN_OPAQUE);
        }
        by_guid.emplace(m.guid, Entry{ m, index });
        _set_bin(index, _bin(m));
        layout_version++;
    }
    content_version++;
    return OK;
}

void MaterialCache::clear()
{
    by_guid.clear();
    free_slots.clear();
    materials.assign(1, default_material());
    bins.assign(1, (uint8_t)RASTER_BIN_OPAQUE);
    bin_version++;
    layout_version++;
    content_version++;
}

GPUMaterial MaterialCache::_build(const Material& p_material, const TextureCache& p_textures)
{
    const Material& m = p_material;
    GPUMaterial g = default_material();
    const auto tex = [&](Guid p_guid) { return p_guid.valid() ? p_textures.bindless_of(p_guid) : TEXTURE_NONE; };
    const bool eye = m.shading_model == ShadingModel::EYE;
    const bool hair = m.shading_model == ShadingModel::HAIR;
    g.mask_tex = tex(m.mask_texture);
    g.base_tex = tex(m.base_color_texture);
    if (eye) {
        g.model_color = instance_tint(vec4(m.iris_color, m.wetness));
        g.model_data = packUnorm2x16(vec2(m.iris_center_u, m.iris_center_v));
        g.model_params = packUnorm4x8(vec4(m.iris_radius, m.iris_depth, m.pupil_size, m.cornea_roughness));
        g.model_extra = packUnorm4x8(vec4(m.iris_caustic, m.lid_shadow, m.vein_softness, m.corner_redness));
        g.skin_tex = instance_tint(vec4(m.iris_inner_color, 1.0f));
        g.skin_params = packUnorm4x8(vec4(m.iris_blend, m.iris_ring, m.iris_ring_softness, m.iris_size / IRIS_SIZE_MAX));
    }
    if (hair) {
        g.model_data = tex(m.flow_texture);
        g.model_color = tex(m.anisotropy_texture);
        g.model_params = packUnorm4x8(vec4(m.strand_variation, m.root_darkening, m.hair_specular / HAIR_SPECULAR_MAX, m.hair_backlight));
    }
    const bool skin = m.active_model() == ShadingModel::SKIN;
    const bool face = skin && m.face_mask_texture.valid();
    if (skin) {
        g.model_params = packUnorm4x8(vec4(m.scatter_radius / SCATTER_RADIUS_MAX_MM, m.translucency, m.wrinkle_scale, m.pore_tiles / PORE_TILES_MAX));
        g.model_color = instance_tint(vec4(m.blush_color, m.blush));
        g.model_data = face ? tex(m.face_mask_texture) : TEXTURE_NONE;
        g.model_extra = face && m.wrinkle_scale > 0.0f ? tex(m.wrinkle_texture) : TEXTURE_NONE;
        g.skin_tex = m.skin_variation > 0.0f ? tex(m.skin_texture) : TEXTURE_NONE;
        g.skin_params = packUnorm4x8(vec4(m.oiliness * 0.5f, m.melanin * 0.5f + 0.5f, m.redness * 0.5f + 0.5f, m.skin_variation));
    }
    const bool foliage = m.active_model() == ShadingModel::FOLIAGE;
    if (foliage) {
        g.model_color = instance_tint(vec4(m.backlight_color, m.backlight));
        g.model_data = m.backlight > 0.0f ? tex(m.backlight_texture) : TEXTURE_NONE;
        g.model_params = (uint32_t)m.backlight_channel;
    }
    if (m.has_surface()) {
        const bool metallic = m.has_metallic();
        g.normal_tex = m.normal_scale > 0.0f ? tex(m.normal_texture) : TEXTURE_NONE;
        if (!eye && !skin && g.normal_tex != TEXTURE_NONE) g.model_extra = floatBitsToUint(p_textures.normal_detail_of(m.normal_texture));
        g.roughness_tex = m.has_roughness() ? tex(m.roughness_texture) : TEXTURE_NONE;
        g.metallic_tex = metallic && m.metallic > 0.0f ? tex(m.metallic_texture) : skin && m.pore_scale > 0.0f ? tex(m.pore_texture) : TEXTURE_NONE;
        g.ao_tex = m.ao_scale > 0.0f ? tex(m.ao_texture) : TEXTURE_NONE;
        g.surface = material_surface(eye ? m.sclera_roughness : m.roughness, metallic ? m.metallic : hair ? m.anisotropy : skin ? m.pore_scale : eye ? m.cornea_bulge : 0.0f, m.ao_scale, m.normal_scale);
    }
    const bool surface_maps = (foliage && g.model_data != TEXTURE_NONE) || g.normal_tex != TEXTURE_NONE || g.roughness_tex != TEXTURE_NONE || g.metallic_tex != TEXTURE_NONE || g.ao_tex != TEXTURE_NONE || g.skin_tex != TEXTURE_NONE;
    g.alpha_cutoff = m.alpha_cutoff;
    g.color = instance_tint(vec4(m.color, m.opacity));
    g.flags = ((uint32_t)m.shading_model & MATERIAL_MODEL_MASK)
            | ((uint32_t)m.alpha_mode << MATERIAL_ALPHA_SHIFT)
            | (m.two_sided ? MATERIAL_FLAG_TWO_SIDED : 0u)
            | (m.cast_shadows ? 0u : MATERIAL_FLAG_NO_SHADOW)
            | ((uint32_t)m.mask_channel << MATERIAL_MASK_CHANNEL_SHIFT)
            | ((uint32_t)m.roughness_channel << MATERIAL_ROUGHNESS_CHANNEL_SHIFT)
            | ((uint32_t)m.metallic_channel << MATERIAL_METALLIC_CHANNEL_SHIFT)
            | ((uint32_t)m.ao_channel << MATERIAL_AO_CHANNEL_SHIFT)
            | (eye || hair || face || g.mask_tex != TEXTURE_NONE || g.base_tex != TEXTURE_NONE || surface_maps ? MATERIAL_FLAG_UV : 0u);
    if (hair && m.hair_strips && g.model_data != TEXTURE_NONE && g.base_tex != TEXTURE_NONE) g.flags |= MATERIAL_FLAG_HAIR_STRIPS;
    return g;
}

uint8_t MaterialCache::_bin(const Material& p_material)
{
    const bool blended = p_material.alpha_mode == AlphaMode::BLEND;
    const bool masked = (blended || p_material.alpha_mode == AlphaMode::MASKED) && p_material.mask_texture.valid();
    return (uint8_t)((blended ? RASTER_BIN_TRANSLUCENT : 0u) | (masked ? RASTER_BIN_MASKED : 0u) | (p_material.two_sided ? RASTER_BIN_TWO_SIDED : 0u));
}

void MaterialCache::_set_bin(uint32_t p_index, uint8_t p_bin)
{
    if (p_index >= bins.size() || bins[p_index] == p_bin) return;
    bins[p_index] = p_bin;
    bin_version++;
}

Error MaterialCache::_grow(uint32_t p_capacity)
{
    using enum Error;
    for (Buffer& b : slot_buffers) {
        if (b.buffer) _retired.push_back({ frame_number, std::move(b) });
        b = dd->buffer_create({ .size = (VkDeviceSize)p_capacity * sizeof(GPUMaterial), .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .device_local = false, .host_visible = true, .pool = dd->bar_pool(), .name = "materials" });
        ERR_FAIL_COND_V_MSG(!b.buffer, FAILED, "MaterialCache: material buffer allocation failed.");
    }
    capacity = p_capacity;
    _uploaded_version.assign(slot_buffers.size(), UINT64_MAX);
    return OK;
}

void MaterialCache::resolve(TextureCache& r_textures)
{
    if (_built_content == content_version && _built_textures == r_textures.version) return;

    materials[MATERIAL_DEFAULT] = default_material();
    for (uint32_t i : free_slots) materials[i] = default_material();
    r_textures.reset_floors();
    for (const auto& [guid, entry] : by_guid) {
        materials[entry.index] = _build(entry.material, r_textures);
        r_textures.raise_floor(entry.material.mask_texture, TextureCache::MASK_SIZE);
    }

    _built_content = content_version;
    _built_textures = r_textures.version;
    version++;
}

void MaterialCache::upload(uint32_t p_frame)
{
    if (p_frame >= slot_buffers.size()) return;
    if (materials.size() > capacity) {
        uint32_t next = capacity ? capacity : INITIAL_CAPACITY;
        while (next < materials.size()) next *= 2;
        if (_grow(next) != Error::OK) return;
    }
    if (_uploaded_version[p_frame] == version) return;

    Buffer& b = slot_buffers[p_frame];
    const VkDeviceSize bytes = (VkDeviceSize)materials.size() * sizeof(GPUMaterial);
    dd->buffer_update(b, materials.data(), bytes);
    dd->buffer_flush(b, 0, bytes);
    _uploaded_version[p_frame] = version;
}

GPUMaterial MaterialCache::default_material()
{
    GPUMaterial g{};
    g.flags = 0u;
    g.mask_tex = TEXTURE_NONE;
    g.alpha_cutoff = 0.5f;
    g.color = 0xFFFFFFFFu;
    g.base_tex = TEXTURE_NONE;
    g.normal_tex = TEXTURE_NONE;
    g.roughness_tex = TEXTURE_NONE;
    g.metallic_tex = TEXTURE_NONE;
    g.ao_tex = TEXTURE_NONE;
    g.skin_tex = TEXTURE_NONE;
    g.surface = material_surface(0.5f, 0.0f, 1.0f, 1.0f);
    return g;
}

}
