#include <core/assets/material_asset.h>
#include <core/assets/asset_common.h>
#include <core/io/file_io.h>
#include <toml++/toml.hpp>
#include <cstring>
#include <sstream>
#include <string>

namespace hh {

const char* alpha_mode_name(AlphaMode p_mode)
{
    switch (p_mode) {
        case AlphaMode::NONE: return "Opaque";
        case AlphaMode::MASKED: return "Masked";
        case AlphaMode::BLEND: return "Transparent";
    }
    return "Opaque";
}

AlphaMode alpha_mode_from_name(const std::string& p_name, AlphaMode p_fallback)
{
    if (p_name == "Opaque") return AlphaMode::NONE;
    if (p_name == "Masked") return AlphaMode::MASKED;
    if (p_name == "Transparent") return AlphaMode::BLEND;
    return p_fallback;
}

const char* shading_model_name(ShadingModel p_model)
{
    switch (p_model) {
        case ShadingModel::DEFAULT_LIT: return "Default Lit";
        case ShadingModel::UNLIT: return "Unlit";
        case ShadingModel::EYE: return "Eye";
        case ShadingModel::HAIR: return "Hair";
        case ShadingModel::SKIN: return "Skin";
        case ShadingModel::FOLIAGE: return "Foliage";
        case ShadingModel::COUNT: break;
    }
    return "Default Lit";
}

ShadingModel shading_model_from_name(const std::string& p_name, ShadingModel p_fallback)
{
    if (p_name == "Subsurface") return ShadingModel::SKIN;
    for (uint8_t i = 0; i < (uint8_t)ShadingModel::COUNT; ++i) {
        if (p_name == shading_model_name((ShadingModel)i)) return (ShadingModel)i;
    }
    return p_fallback;
}

namespace {

struct LegacyParams
{
    AlphaMode alpha_mode;
    bool two_sided;
    TextureChannel mask_channel;
    Guid mask_texture;
    float alpha_cutoff;
    glm::vec3 color;
    float opacity;
};
static constexpr uint8_t COOKED_REVISION = 9;
static constexpr size_t COOKED_SIZE = sizeof(MaterialParams) + 1;
static_assert(sizeof(LegacyParams) == 40 && sizeof(LegacyParams) != COOKED_SIZE);

struct Reader
{
    toml::node_view<const toml::node> section;

    void operator()(const char* p_key, float& r_v) { r_v = (float)section[p_key].value_or((double)r_v); }
    void operator()(const char* p_key, bool& r_v) { r_v = section[p_key].value_or(r_v); }
    void operator()(const char* p_key, Guid& r_v)
    {
        auto n = section[p_key];
        if (n.as_table()) n = n["texture"];
        r_v = Guid::from_string(n.value_or(std::string{}));
    }
    void operator()(const char* p_key, glm::vec3& r_v)
    {
        if (const toml::array* c = section[p_key].as_array(); c && c->size() == 3) {
            for (size_t i = 0; i < 3; ++i) r_v[(int)i] = (float)(*c)[i].value_or((double)r_v[(int)i]);
        }
    }
    void operator()(const char* p_key, TextureChannel& r_v) { r_v = texture_channel_from_name(section[p_key].value_or(std::string{}), r_v); }
    void operator()(const char* p_key, AlphaMode& r_v) { r_v = alpha_mode_from_name(section[p_key].value_or(std::string{}), r_v); }
    void operator()(const char* p_key, ShadingModel& r_v) { r_v = shading_model_from_name(section[p_key].value_or(std::string{}), r_v); }
};

struct Writer
{
    toml::table& out;

    void operator()(const char* p_key, float p_v) { out.insert_or_assign(p_key, (double)p_v); }
    void operator()(const char* p_key, bool p_v) { out.insert_or_assign(p_key, p_v); }
    void operator()(const char* p_key, Guid p_v) { out.insert_or_assign(p_key, p_v.valid() ? p_v.to_string() : std::string{}); }
    void operator()(const char* p_key, const glm::vec3& p_v) { out.insert_or_assign(p_key, toml::array{ (double)p_v.x, (double)p_v.y, (double)p_v.z }); }
    void operator()(const char* p_key, TextureChannel p_v) { out.insert_or_assign(p_key, texture_channel_name(p_v)); }
    void operator()(const char* p_key, AlphaMode p_v) { out.insert_or_assign(p_key, alpha_mode_name(p_v)); }
    void operator()(const char* p_key, ShadingModel p_v) { out.insert_or_assign(p_key, shading_model_name(p_v)); }
};

template <typename P, typename V>
void _fields(P& m, V&& v)
{
    v("shading_model", m.shading_model);
    v("alpha_mode", m.alpha_mode);
    v("two_sided", m.two_sided);
    v("cast_shadows", m.cast_shadows);
    v("mask_texture", m.mask_texture);
    v("mask_channel", m.mask_channel);
    v("alpha_cutoff", m.alpha_cutoff);
    v("color", m.color);
    v("opacity", m.opacity);
    v("base_color_texture", m.base_color_texture);
    v("iris_color", m.iris_color);
    v("iris_center_u", m.iris_center_u);
    v("iris_center_v", m.iris_center_v);
    v("iris_radius", m.iris_radius);
    v("iris_depth", m.iris_depth);
    v("pupil_size", m.pupil_size);
    v("cornea_roughness", m.cornea_roughness);
    v("sclera_roughness", m.sclera_roughness);
    v("iris_caustic", m.iris_caustic);
    v("lid_shadow", m.lid_shadow);
    v("vein_softness", m.vein_softness);
    v("corner_redness", m.corner_redness);
    v("wetness", m.wetness);
    v("cornea_bulge", m.cornea_bulge);
    v("iris_inner_color", m.iris_inner_color);
    v("iris_blend", m.iris_blend);
    v("iris_size", m.iris_size);
    v("iris_ring", m.iris_ring);
    v("iris_ring_softness", m.iris_ring_softness);
    v("flow_texture", m.flow_texture);
    v("anisotropy_texture", m.anisotropy_texture);
    v("anisotropy", m.anisotropy);
    v("strand_variation", m.strand_variation);
    v("root_darkening", m.root_darkening);
    v("hair_specular", m.hair_specular);
    v("hair_backlight", m.hair_backlight);
    v("hair_strips", m.hair_strips);
    v("scatter_radius", m.scatter_radius);
    v("translucency", m.translucency);
    v("blush_color", m.blush_color);
    v("blush", m.blush);
    v("face_mask_texture", m.face_mask_texture);
    v("wrinkle_texture", m.wrinkle_texture);
    v("wrinkle_scale", m.wrinkle_scale);
    v("pore_texture", m.pore_texture);
    v("pore_scale", m.pore_scale);
    v("pore_tiles", m.pore_tiles);
    v("skin_texture", m.skin_texture);
    v("skin_variation", m.skin_variation);
    v("oiliness", m.oiliness);
    v("melanin", m.melanin);
    v("redness", m.redness);
    v("backlight_color", m.backlight_color);
    v("backlight", m.backlight);
    v("backlight_texture", m.backlight_texture);
    v("backlight_channel", m.backlight_channel);
    v("normal_texture", m.normal_texture);
    v("normal_scale", m.normal_scale);
    v("roughness", m.roughness);
    v("roughness_texture", m.roughness_texture);
    v("roughness_channel", m.roughness_channel);
    v("metallic", m.metallic);
    v("metallic_texture", m.metallic_texture);
    v("metallic_channel", m.metallic_channel);
    v("ao_texture", m.ao_texture);
    v("ao_scale", m.ao_scale);
    v("ao_channel", m.ao_channel);
}

}

Error MaterialAsset::load(const std::filesystem::path& p_path)
{
    using enum Error;
    toml::table tbl;
    try { tbl = toml::parse_file(p_path.string()); }
    catch (const toml::parse_error&) { return FAILED; }

    const toml::table& t = tbl;
    auto asset = t["asset"];
    if (asset_type_from_u32((uint32_t)asset["type"].value_or<int64_t>(0)) != AssetType::MATERIAL) return FAILED;

    *this = MaterialAsset{};
    guid = Guid::from_string(asset["guid"].value_or(std::string{}));
    _fields(static_cast<MaterialParams&>(*this), Reader{ t[asset_type_section(AssetType::MATERIAL)] });
    if (active_model() == ShadingModel::HAIR) Reader{ t[asset_type_section(AssetType::MATERIAL)] }("hair_color", color);

    if (const toml::table* rec = t["import"].as_table()) {
        import.source = (*rec)["source"].value_or(std::string{});
        import.name = (*rec)["name"].value_or(std::string{});
    }
    return OK;
}

Error MaterialAsset::save(const std::filesystem::path& p_path) const
{
    using enum Error;
    toml::table m;
    _fields(static_cast<const MaterialParams&>(*this), Writer{ m });
    toml::table tbl {
        { "asset", toml::table{
            { "version", (int64_t)ASSET_VERSION },
            { "guid", guid.to_string() },
            { "type", (int64_t)AssetType::MATERIAL } }},
        { std::string(asset_type_section(AssetType::MATERIAL)), std::move(m) },
    };
    if (!import.source.empty()) {
        tbl.insert_or_assign("import", toml::table{
            { "source", import.source },
            { "name", import.name } });
    }
    std::ostringstream ss;
    ss << tbl;
    return write_file_atomic(p_path, ss.str()) ? OK : FAILED;
}

Error MaterialAsset::load_cooked(const std::filesystem::path& p_path)
{
    using enum Error;
    AssetHeader header{};
    std::vector<uint8_t> payload;
    if (!read_cooked_asset(p_path, AssetType::MATERIAL, header, payload)) return FAILED;

    MaterialParams p;
    if (payload.size() == COOKED_SIZE && payload.back() == COOKED_REVISION) {
        std::memcpy(&p, payload.data(), sizeof(p));
    } else if (payload.size() == sizeof(LegacyParams)) {
        LegacyParams old;
        std::memcpy(&old, payload.data(), sizeof(old));
        p.alpha_mode = old.alpha_mode;
        p.two_sided = old.two_sided;
        p.mask_channel = old.mask_channel;
        p.mask_texture = old.mask_texture;
        p.alpha_cutoff = old.alpha_cutoff;
        p.color = old.color;
        p.opacity = old.opacity;
    } else {
        return FAILED;
    }
    if (p.alpha_mode > AlphaMode::BLEND || p.shading_model >= ShadingModel::COUNT || p.mask_channel > TextureChannel::A) return FAILED;
    if (p.roughness_channel > TextureChannel::A || p.metallic_channel > TextureChannel::A || p.ao_channel > TextureChannel::A || p.backlight_channel > TextureChannel::A) return FAILED;

    *this = MaterialAsset{};
    static_cast<MaterialParams&>(*this) = p;
    guid = header.guid;
    return OK;
}

Error MaterialAsset::save_cooked(const std::filesystem::path& p_path) const
{
    using enum Error;
    const MaterialParams& p = *this;
    uint8_t payload[COOKED_SIZE];
    std::memcpy(payload, &p, sizeof(p));
    payload[sizeof(p)] = COOKED_REVISION;
    return write_cooked_asset(p_path, AssetType::MATERIAL, guid, payload, sizeof(payload)) ? OK : FAILED;
}

}
