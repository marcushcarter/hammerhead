#include <editor/assets/import/model_cooker.h>
#include <editor/assets/import/clip_analyzer.h>
#include <editor/application/editor_context.h>
#include <editor/assets/import/animation_cooker.h>
#include <editor/assets/import/material_guess.h>
#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/import/skeleton_cooker.h>
#include <core/assets/asset_common.h>
#include <core/assets/mesh.h>
#include <core/assets/material_asset.h>
#include <core/project/project.h>
#include <core/threading/jobs.h>
#include <core/base/error.h>
#include <core/io/file_io.h>
#include <core/io/image_io.h>
#include <assimp/config.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/material.h>
#include <assimp/GltfMaterial.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <toml++/toml.hpp>
#include <stb_image.h>
#include <vector>

namespace hh {

struct MapRef { std::filesystem::path source; TextureUsage usage = TextureUsage::COLOR; float alpha_cutoff = 0.0f; bool flip_green = false; };
struct SlotMaps
{
    MaterialKind kind = MaterialKind::GENERIC;
    MapRef base;
    MapRef normal;
    MapRef opacity;
    MapRef roughness;
    MapRef metallic;
    MapRef ao;
    MapRef flow;
    MapRef anisotropy;
    MapRef backlight;
    MapRef face_mask;
    MapRef wrinkle;
    bool gltf = false;
    bool packed = false;
    bool found_roughness = false;
    bool found_metallic = false;
    bool strips = false;
    float opacity_factor = 1.0f;
    AlphaMode alpha_mode = AlphaMode::NONE;
    TextureChannel mask_channel = TextureChannel::A;
    float alpha_cutoff = 0.5f;
};

struct MapSource
{
    const aiScene* scene = nullptr;
    std::filesystem::path model;
    std::filesystem::path dir;
    std::filesystem::path embedded_dir;
    std::vector<std::filesystem::path> images;
    bool character = false;
};

struct FreshMaterial
{
    MaterialAsset material;
    bool roughness_authored = false;
    bool metallic_authored = false;
};

struct AlphaStats
{
    float clear = 0.0f;
    float solid = 1.0f;
    float peak = 1.0f;
};

static constexpr float CUTOUT_CLEAR_MIN = 0.01f;
static constexpr float CUTOUT_BINARY_MIN = 0.6f;
static constexpr float CUTOUT_BLEND_CLEAR_MIN = 0.05f;
static constexpr float OPAQUE_SOLID_MIN = 0.9999f;
static constexpr float CUTOUT_CUTOFF_MIN = 0.1f;
static constexpr float CUTOUT_PEAK_PERCENTILE = 0.95f;
static constexpr const char* EMBEDDED_DIR = "Embedded";
static constexpr glm::vec3 DEFAULT_IRIS_COLOR = glm::vec3(0.45f, 0.30f, 0.18f);
static constexpr glm::vec3 DEFAULT_BROW_COLOR = glm::vec3(0.17f, 0.13f, 0.10f);
static constexpr glm::vec3 DEFAULT_LASH_COLOR = glm::vec3(0.141f, 0.106f, 0.094f);
static constexpr float FBX_DEFAULT_SHININESS = 20.0f;
static constexpr float TRANSMISSIVE_MIN = 0.5f;
static constexpr float TRANSMISSIVE_OPACITY = 0.25f;
static constexpr float COLOR_WHITE_MIN = 0.999f;

static std::string _file_safe(std::string p_name);

static std::filesystem::path _texture_path(const std::filesystem::path& p_source_dir, const aiString& p_ref)
{
    std::filesystem::path p(std::u8string_view(reinterpret_cast<const char8_t*>(p_ref.C_Str()), p_ref.length));
    if (p.is_relative()) p = p_source_dir / p;
    p = p.lexically_normal();
    std::error_code ec;
    if (std::filesystem::exists(p, ec)) return p;
    const std::filesystem::path flat = p_source_dir / p.filename();
    return std::filesystem::exists(flat, ec) ? flat : std::filesystem::path{};
}

void ModelCooker::fbx_to_meters(const aiScene* p_scene)
{
    float unit_cm = 0.0f;
    if (!p_scene->mMetaData || !p_scene->mMetaData->Get("UnitScaleFactor", unit_cm) || unit_cm <= 0.0f) return;
    aiMatrix4x4 to_meters;
    aiMatrix4x4::Scaling(aiVector3D(unit_cm * 0.01f), to_meters);
    p_scene->mRootNode->mTransformation = to_meters * p_scene->mRootNode->mTransformation;
}

static AlphaMode _alpha_mode(const aiMaterial* p_mat)
{
    aiString mode;
    if (p_mat->Get("$mat.gltf.alphaMode", 0, 0, mode) != AI_SUCCESS) return AlphaMode::NONE;
    if (std::strcmp(mode.C_Str(), "MASK") == 0) return AlphaMode::MASKED;
    if (std::strcmp(mode.C_Str(), "BLEND") == 0) return AlphaMode::BLEND;
    return AlphaMode::NONE;
}

static float _alpha_cutoff(const aiMaterial* p_mat)
{
    float f = 0.5f;
    p_mat->Get("$mat.gltf.alphaCutoff", 0, 0, f);
    return f;
}

static float _base_opacity(const aiMaterial* p_mat)
{
    aiColor4D c(1.0f, 1.0f, 1.0f, 1.0f);
    if (p_mat->Get(AI_MATKEY_BASE_COLOR, c) != AI_SUCCESS) return 1.0f;
    return std::clamp(c.a, 0.0f, 1.0f);
}

static AlphaStats _alpha_stats(const std::filesystem::path& p_path, uint32_t p_channel)
{
    AlphaStats stats;
    auto img = ImageIO::load_from_file<uint8_t, 4>(p_path.wstring());
    if (!img.valid()) return stats;
    uint64_t histogram[256] = {};
    const size_t count = (size_t)img.width * (size_t)img.height;
    const uint8_t* px = reinterpret_cast<const uint8_t*>(img.pixels);
    for (size_t i = 0; i < count; ++i) histogram[px[i * 4 + p_channel]]++;
    ImageIO::free_image(img);

    uint64_t clear = 0, solid = 0;
    for (uint32_t v = 0; v < 8; ++v) clear += histogram[v];
    for (uint32_t v = 248; v < 256; ++v) solid += histogram[v];
    stats.clear = (float)((double)clear / (double)count);
    stats.solid = (float)((double)solid / (double)count);
    const uint64_t target = (uint64_t)((double)(count - clear) * CUTOUT_PEAK_PERCENTILE);
    uint64_t seen = 0;
    for (uint32_t v = 8; v < 256; ++v) {
        seen += histogram[v];
        if (seen < target) continue;
        stats.peak = (float)v / 255.0f;
        break;
    }
    return stats;
}

static int _image_channels(const std::filesystem::path& p_path)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, p_path.wstring().c_str(), L"rb") != 0 || !f) return 0;
    int w = 0, h = 0, c = 0;
    const bool ok = stbi_info_from_file(f, &w, &h, &c) != 0;
    std::fclose(f);
    return ok ? c : 0;
}

static std::string _material_name(const aiMaterial* p_mat)
{
    aiString name;
    return p_mat->Get(AI_MATKEY_NAME, name) == AI_SUCCESS ? std::string(name.C_Str()) : std::string{};
}

static MaterialKind _material_kind(const aiMaterial* p_mat, const std::filesystem::path& p_base, const MapSource& p_source)
{
    MaterialKind kind = material_kind_guess(_material_name(p_mat), p_source.character);
    if (kind == MaterialKind::GENERIC && !p_base.empty()) kind = material_kind_guess(p_base.stem().string(), p_source.character);
    for (uint32_t i = 0; i < p_source.scene->mNumMeshes && kind == MaterialKind::GENERIC; i++) {
        const aiMesh* mesh = p_source.scene->mMeshes[i];
        if (p_source.scene->mMaterials[mesh->mMaterialIndex] == p_mat) kind = material_kind_guess(mesh->mName.C_Str(), false);
    }
    return kind;
}

static std::filesystem::path _extract_embedded(const MapSource& p_source, const char* p_ref)
{
    const aiTexture* tex = p_source.scene->GetEmbeddedTexture(p_ref);
    if (!tex || !tex->pcData || tex->mWidth == 0) return {};
    uint32_t index = 0;
    while (index < p_source.scene->mNumTextures && p_source.scene->mTextures[index] != tex) index++;
    std::string stem = _file_safe(std::filesystem::path((const char8_t*)tex->mFilename.C_Str()).stem().string());
    if (stem.empty() || stem[0] == '*') stem = _file_safe(p_source.model.stem().string()) + "_texture";
    stem += "_" + std::to_string(index);

    std::error_code ec;
    std::filesystem::create_directories(p_source.embedded_dir, ec);
    if (tex->mHeight == 0) {
        const std::string ext = tex->achFormatHint[0] ? _file_safe(tex->achFormatHint) : std::string("png");
        const std::filesystem::path path = p_source.embedded_dir / (stem + "." + ext);
        return write_file_atomic(path, tex->pcData, tex->mWidth) ? path : std::filesystem::path{};
    }
    auto img = ImageIO::create<uint8_t, 4>((int)tex->mWidth, (int)tex->mHeight);
    if (!img.valid()) return {};
    for (size_t i = 0; i < (size_t)tex->mWidth * tex->mHeight; ++i) {
        const aiTexel& t = tex->pcData[i];
        uint8_t* px = reinterpret_cast<uint8_t*>(img.pixels) + i * 4;
        px[0] = t.r;
        px[1] = t.g;
        px[2] = t.b;
        px[3] = t.a;
    }
    const std::filesystem::path path = p_source.embedded_dir / (stem + ".png");
    const bool ok = ImageIO::save_png(path.wstring(), img);
    ImageIO::free_image(img);
    return ok ? path : std::filesystem::path{};
}

static MapRef _find_map(const aiMaterial* p_mat, std::initializer_list<aiTextureType> p_types, TextureUsage p_usage, const MapSource& p_source)
{
    for (aiTextureType type : p_types) {
        if (p_mat->GetTextureCount(type) == 0) continue;
        aiString ref;
        if (p_mat->GetTexture(type, 0, &ref) != AI_SUCCESS || ref.length == 0) continue;
        const bool embedded = p_source.scene->GetEmbeddedTexture(ref.C_Str()) != nullptr;
        const std::filesystem::path path = embedded ? _extract_embedded(p_source, ref.C_Str()) : _texture_path(p_source.dir, ref);
        if (path.empty()) {
            log_write("ModelCooker: texture '%s' not found.", ref.C_Str());
            continue;
        }
        return { path, p_usage };
    }
    return {};
}

static void _resolve_alpha(const aiMaterial* p_mat, SlotMaps& r_maps)
{
    aiString tag;
    const bool tagged = p_mat->Get("$mat.gltf.alphaMode", 0, 0, tag) == AI_SUCCESS;
    r_maps.alpha_mode = _alpha_mode(p_mat);
    r_maps.alpha_cutoff = _alpha_cutoff(p_mat);
    if (tagged && r_maps.alpha_mode == AlphaMode::NONE) return;

    if (r_maps.opacity.source == r_maps.base.source) r_maps.opacity = {};
    const bool separate = !r_maps.opacity.source.empty();
    const std::filesystem::path& source = separate ? r_maps.opacity.source : r_maps.base.source;
    if (source.empty()) return;
    const int channels = _image_channels(source);
    const bool alpha = channels == 2 || channels == 4;
    if (separate && !alpha) r_maps.mask_channel = TextureChannel::R;
    if (!separate && !alpha) return;

    if (r_maps.alpha_mode != AlphaMode::MASKED || r_maps.strips) {
        const AlphaStats stats = _alpha_stats(source, (uint32_t)r_maps.mask_channel);
        if (r_maps.alpha_mode == AlphaMode::BLEND) {
            const bool hair = material_kind_is_hair(r_maps.kind);
            if (!hair && _base_opacity(p_mat) < 1.0f) return;
            if (stats.solid >= OPAQUE_SOLID_MIN) r_maps.alpha_mode = AlphaMode::NONE;
            else if (hair || stats.clear >= CUTOUT_BLEND_CLEAR_MIN) r_maps.alpha_mode = AlphaMode::MASKED;
        } else if (stats.clear >= CUTOUT_CLEAR_MIN && (separate || stats.clear + stats.solid >= CUTOUT_BINARY_MIN)) {
            r_maps.alpha_mode = AlphaMode::MASKED;
        }
        if (r_maps.alpha_mode != AlphaMode::MASKED) return;
        r_maps.alpha_cutoff = std::clamp(stats.peak * 0.5f, CUTOUT_CUTOFF_MIN, 0.5f);
    }
    if (!separate) r_maps.base.alpha_cutoff = r_maps.alpha_cutoff;
}

static float _opacity(const aiMaterial* p_mat, bool p_gltf)
{
    float transmission = 0.0f;
    if (p_mat->Get(AI_MATKEY_TRANSMISSION_FACTOR, transmission) == AI_SUCCESS && transmission >= TRANSMISSIVE_MIN) return TRANSMISSIVE_OPACITY;
    float opacity = 1.0f;
    if (!p_gltf && p_mat->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS && opacity > 0.01f && opacity < 0.99f) return opacity;
    return _base_opacity(p_mat);
}

static void _find_near_maps(const aiMaterial* p_mat, const MapSource& p_source, SlotMaps& r_maps)
{
    const std::string name = _material_name(p_mat);
    const std::string base = r_maps.base.source.stem().string();
    const auto find = [&](MapKind p_map) { return material_images_find(p_source.images, { name, base }, p_map); };
    const auto fill = [&](MapRef& r_ref, MapKind p_map, TextureUsage p_usage) {
        if (!r_ref.source.empty()) return false;
        const std::vector<std::filesystem::path> found = find(p_map);
        if (found.empty()) return false;
        r_ref = { found[0], p_usage };
        return true;
    };
    if (r_maps.base.source.empty()) {
        std::vector<std::filesystem::path> found = find(MapKind::BASE);
        if (r_maps.kind == MaterialKind::EYE) {
            MaterialParams scratch;
            std::stable_partition(found.begin(), found.end(), [&](const std::filesystem::path& p) { return material_iris_find(p, scratch); });
        }
        if (!found.empty()) r_maps.base = { found[0], TextureUsage::COLOR };
    }
    if (!fill(r_maps.normal, MapKind::NORMAL, TextureUsage::NORMAL)) r_maps.normal.flip_green = fill(r_maps.normal, MapKind::NORMAL_DX, TextureUsage::NORMAL);
    if (r_maps.roughness.source.empty() && r_maps.metallic.source.empty() && fill(r_maps.roughness, MapKind::PACKED, TextureUsage::MASK)) {
        r_maps.metallic = r_maps.roughness;
        if (r_maps.ao.source.empty()) r_maps.ao = r_maps.roughness;
        r_maps.packed = r_maps.found_roughness = r_maps.found_metallic = true;
    }
    r_maps.found_roughness |= fill(r_maps.roughness, MapKind::ROUGHNESS, TextureUsage::MASK);
    r_maps.found_metallic |= fill(r_maps.metallic, MapKind::METALLIC, TextureUsage::MASK);
    fill(r_maps.ao, MapKind::AO, TextureUsage::MASK);
    fill(r_maps.opacity, MapKind::OPACITY, TextureUsage::MASK);
    if (r_maps.kind == MaterialKind::HAIR) {
        const auto fill_hair = [&](MapRef& r_ref, MapKind p_map, TextureUsage p_usage) {
            if (!r_ref.source.empty()) return;
            const std::vector<std::filesystem::path> found = material_hair_images_find(p_source.images, p_map);
            if (found.size() == 1) r_ref = { found[0], p_usage };
        };
        fill(r_maps.flow, MapKind::FLOW, TextureUsage::LINEAR);
        fill_hair(r_maps.flow, MapKind::FLOW, TextureUsage::LINEAR);
        fill(r_maps.anisotropy, MapKind::ANISOTROPY, TextureUsage::LINEAR);
        fill_hair(r_maps.anisotropy, MapKind::ANISOTROPY, TextureUsage::LINEAR);
        fill_hair(r_maps.base, MapKind::BASE, TextureUsage::COLOR);
        r_maps.strips = !r_maps.flow.source.empty() && !r_maps.base.source.empty() && material_image_is_strands(r_maps.base.source);
    }
    if (r_maps.kind == MaterialKind::FOLIAGE) fill(r_maps.backlight, MapKind::BACKLIGHT, TextureUsage::MASK);
    if (r_maps.kind == MaterialKind::SKIN) {
        fill(r_maps.face_mask, MapKind::FACE_MASK, TextureUsage::LINEAR);
        fill(r_maps.wrinkle, MapKind::WRINKLE, TextureUsage::NORMAL);
    }
}

static SlotMaps _resolve_maps(const aiMaterial* p_mat, const MapSource& p_source)
{
    SlotMaps maps;
    maps.base = _find_map(p_mat, { aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE }, TextureUsage::COLOR, p_source);
    maps.opacity = _find_map(p_mat, { aiTextureType_OPACITY }, TextureUsage::MASK, p_source);
    maps.normal = _find_map(p_mat, { aiTextureType_NORMALS, aiTextureType_NORMAL_CAMERA }, TextureUsage::NORMAL, p_source);
    if (maps.normal.source.empty()) {
        const MapRef bump = _find_map(p_mat, { aiTextureType_HEIGHT }, TextureUsage::NORMAL, p_source);
        if (!bump.source.empty() && texture_usage_guess(bump.source) == TextureUsage::NORMAL) maps.normal = bump;
    }
    maps.roughness = _find_map(p_mat, { aiTextureType_DIFFUSE_ROUGHNESS }, TextureUsage::MASK, p_source);
    if (maps.roughness.source.empty()) {
        const MapRef shininess = _find_map(p_mat, { aiTextureType_SHININESS }, TextureUsage::MASK, p_source);
        if (!shininess.source.empty() && material_image_is_roughness(shininess.source)) maps.roughness = shininess;
    }
    maps.metallic = _find_map(p_mat, { aiTextureType_METALNESS }, TextureUsage::MASK, p_source);
    maps.ao = _find_map(p_mat, { aiTextureType_AMBIENT_OCCLUSION, aiTextureType_LIGHTMAP }, TextureUsage::MASK, p_source);
    aiString tag;
    maps.gltf = p_mat->Get("$mat.gltf.alphaMode", 0, 0, tag) == AI_SUCCESS;
    maps.packed = maps.gltf || (!maps.roughness.source.empty() && maps.roughness.source == maps.metallic.source);
    maps.kind = _material_kind(p_mat, maps.base.source, p_source);
    maps.opacity_factor = _opacity(p_mat, maps.gltf);
    if (material_kind_is_hair(maps.kind)) maps.anisotropy = _find_map(p_mat, { aiTextureType_ANISOTROPY }, TextureUsage::LINEAR, p_source);
    _find_near_maps(p_mat, p_source, maps);
    _resolve_alpha(p_mat, maps);
    if (maps.alpha_mode == AlphaMode::NONE && maps.opacity_factor < 1.0f && (!maps.gltf || maps.opacity_factor == TRANSMISSIVE_OPACITY)) maps.alpha_mode = AlphaMode::BLEND;
    if (maps.alpha_mode == AlphaMode::BLEND && material_kind_is_hair(maps.kind)) maps.alpha_mode = AlphaMode::NONE;
    if (maps.alpha_mode == AlphaMode::NONE) maps.opacity = {};
    return maps;
}

static bool _same_texture(const TextureCooker::Job& p_job, const MapRef& p_ref)
{
    return p_job.source == p_ref.source;
}

static std::vector<TextureCooker::Job> _texture_jobs(const ModelCooker::Job& p_job, const std::vector<SlotMaps>& p_maps, std::vector<std::filesystem::path>& r_finals)
{
    std::vector<TextureCooker::Job> jobs;
    std::vector<std::filesystem::path> used;
    const std::filesystem::path& dir = p_job.dst_dir;

    std::vector<MapRef> refs;
    for (const SlotMaps& m : p_maps) {
        refs.push_back(m.base);
        refs.push_back(m.normal);
        refs.push_back(m.opacity);
        refs.push_back(m.roughness);
        refs.push_back(m.metallic);
        refs.push_back(m.ao);
        refs.push_back(m.flow);
        refs.push_back(m.anisotropy);
        refs.push_back(m.backlight);
        refs.push_back(m.face_mask);
        refs.push_back(m.wrinkle);
    }
    for (const MapRef& r : refs) {
        if (r.source.empty()) continue;
        bool seen = false;
        for (const TextureCooker::Job& j : jobs) seen = seen || _same_texture(j, r);
        if (seen) continue;

        const std::wstring base = r.source.stem().wstring();
        std::filesystem::path dst = dir / (base + L".texture");
        for (uint32_t i = 1; std::find(used.begin(), used.end(), dst) != used.end(); ++i) dst = dir / (base + L"_" + std::to_wstring(i) + L".texture");
        used.push_back(dst);

        TextureCooker::Job tex;
        tex.source = r.source;
        tex.dst_texture_asset = dst;
        std::filesystem::path saved_source;
        std::error_code exists_ec;
        if (!std::filesystem::exists(dst, exists_ec) || !TextureCooker::load_settings(dst, tex.settings, saved_source)) {
            tex.settings = p_job.settings.texture_settings;
            tex.settings.usage = r.usage;
            tex.settings.flip_green = tex.settings.flip_green || r.flip_green;
            tex.settings.source_channel = -1;
            tex.settings.alpha_cutoff = r.alpha_cutoff;
        }
        std::filesystem::path content_bin;
        if (AssetImportTracker::resolve_import(*p_job.project, AssetType::TEXTURE, dst, tex.guid, content_bin) != Error::OK) {
            log_write("ModelCooker: '%s' exists and is not a texture.", dst.string().c_str());
            continue;
        }
        const ImportSession::Staged staged = p_job.session->stage(*p_job.project, dst, tex.guid, true, false);
        tex.dst_texture_asset = staged.asset;
        tex.content_bin = staged.content_bin;
        jobs.push_back(std::move(tex));
        r_finals.push_back(dst);
    }
    return jobs;
}

static Guid _texture_guid(const std::vector<TextureCooker::Job>& p_jobs, const MapRef& p_ref)
{
    if (p_ref.source.empty()) return {};
    for (const TextureCooker::Job& j : p_jobs) {
        if (_same_texture(j, p_ref)) return j.guid;
    }
    return {};
}

static std::string _file_safe(std::string p_name)
{
    for (char& c : p_name) {
        if ((unsigned char)c < 32 || std::strchr("<>:\"/\\|?*", c)) c = '_';
    }
    while (!p_name.empty() && (p_name.back() == ' ' || p_name.back() == '.')) p_name.pop_back();
    while (!p_name.empty() && p_name.front() == ' ') p_name.erase(p_name.begin());
    return p_name;
}

static std::string _material_file_name(std::string p_name, uint32_t p_slot)
{
    p_name = _file_safe(std::move(p_name));
    if (p_name.empty()) p_name = "Material_" + std::to_string(p_slot);
    return p_name;
}

static uint64_t _scene_triangles(const aiScene* p_scene)
{
    uint64_t tris = 0;
    for (uint32_t i = 0; i < p_scene->mNumMeshes; i++) tris += p_scene->mMeshes[i]->mNumFaces;
    return tris;
}

static float _linear_to_srgb(float p_c)
{
    p_c = std::clamp(p_c, 0.0f, 1.0f);
    return p_c <= 0.0031308f ? p_c * 12.92f : 1.055f * std::pow(p_c, 1.0f / 2.4f) - 0.055f;
}

static glm::vec3 _base_color(const aiMaterial* p_mat)
{
    aiColor4D c(1.0f, 1.0f, 1.0f, 1.0f);
    if (p_mat->Get(AI_MATKEY_BASE_COLOR, c) != AI_SUCCESS) {
        aiColor3D d(1.0f, 1.0f, 1.0f);
        if (p_mat->Get(AI_MATKEY_COLOR_DIFFUSE, d) != AI_SUCCESS) return glm::vec3(1.0f);
        c = aiColor4D(d.r, d.g, d.b, 1.0f);
    }
    return glm::vec3(_linear_to_srgb(c.r), _linear_to_srgb(c.g), _linear_to_srgb(c.b));
}

static float _factor(const aiMaterial* p_mat, const char* p_key, unsigned int p_type, unsigned int p_index, float p_fallback)
{
    float f = p_fallback;
    p_mat->Get(p_key, p_type, p_index, f);
    return std::clamp(f, 0.0f, 1.0f);
}

static void _build_surface(const std::vector<TextureCooker::Job>& p_textures, const aiMaterial* p_mat, const SlotMaps& p_maps, FreshMaterial& r_fresh)
{
    MaterialAsset& m = r_fresh.material;
    const MaterialParams defaults;
    m.normal_texture = _texture_guid(p_textures, p_maps.normal);
    m.roughness_texture = _texture_guid(p_textures, p_maps.roughness);
    m.metallic_texture = _texture_guid(p_textures, p_maps.metallic);
    m.ao_texture = _texture_guid(p_textures, p_maps.ao);
    if (m.roughness_texture.valid()) m.roughness_channel = p_maps.packed && (!p_maps.found_roughness || p_maps.roughness.source == p_maps.metallic.source) ? TextureChannel::G : TextureChannel::R;
    if (m.metallic_texture.valid()) m.metallic_channel = p_maps.packed && (!p_maps.found_metallic || p_maps.roughness.source == p_maps.metallic.source) ? TextureChannel::B : TextureChannel::R;

    float roughness = defaults.roughness;
    float metallic = defaults.metallic;
    float shininess = 0.0f;
    float value = 0.0f;
    if (p_mat->Get(AI_MATKEY_ROUGHNESS_FACTOR, value) == AI_SUCCESS) {
        roughness = value;
        r_fresh.roughness_authored = p_maps.gltf || p_mat->Get(AI_MATKEY_SHININESS, shininess) != AI_SUCCESS || shininess != FBX_DEFAULT_SHININESS;
    } else if (p_mat->Get(AI_MATKEY_GLOSSINESS_FACTOR, value) == AI_SUCCESS) {
        roughness = 1.0f - value;
        r_fresh.roughness_authored = true;
    } else if (p_mat->Get(AI_MATKEY_SHININESS, value) == AI_SUCCESS && value > 0.0f) {
        roughness = std::sqrt(2.0f / (value + 2.0f));
        r_fresh.roughness_authored = true;
    }
    if (p_mat->Get(AI_MATKEY_METALLIC_FACTOR, value) == AI_SUCCESS) {
        metallic = value;
        r_fresh.metallic_authored = true;
    }
    if (p_maps.gltf && roughness >= 1.0f) {
        if (metallic >= 1.0f) r_fresh.metallic_authored = false;
        if (p_maps.kind != MaterialKind::GENERIC) r_fresh.roughness_authored = false;
        else m.roughness = 1.0f;
    }
    if (r_fresh.roughness_authored) m.roughness = std::clamp(roughness, 0.0f, 1.0f);
    if (r_fresh.metallic_authored) m.metallic = std::clamp(metallic, 0.0f, 1.0f);
    if (m.roughness_texture.valid()) {
        m.roughness = p_maps.gltf && !p_maps.found_roughness ? std::clamp(roughness, 0.0f, 1.0f) : 1.0f;
        r_fresh.roughness_authored = true;
    }
    if (m.metallic_texture.valid()) {
        m.metallic = p_maps.gltf && !p_maps.found_metallic ? std::clamp(metallic, 0.0f, 1.0f) : 1.0f;
        r_fresh.metallic_authored = true;
    }
    m.normal_scale = _factor(p_mat, AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0), 1.0f);
    m.ao_scale = _factor(p_mat, AI_MATKEY_GLTF_TEXTURE_STRENGTH(aiTextureType_LIGHTMAP, 0), 1.0f);
}

static void _update_surface(const FreshMaterial& p_from, MaterialAsset& r_m)
{
    const MaterialAsset& p_fresh = p_from.material;
    const MaterialParams defaults;
    if (p_fresh.normal_texture.valid() || !r_m.normal_texture.valid()) {
        r_m.normal_texture = p_fresh.normal_texture;
        r_m.normal_scale = p_fresh.normal_scale;
    }
    if (p_fresh.roughness_texture.valid() || !r_m.roughness_texture.valid()) {
        r_m.roughness_texture = p_fresh.roughness_texture;
        r_m.roughness_channel = p_fresh.roughness_channel;
        if (p_from.roughness_authored || r_m.roughness == defaults.roughness) r_m.roughness = p_fresh.roughness;
    }
    if (p_fresh.metallic_texture.valid() || !r_m.metallic_texture.valid()) {
        r_m.metallic_texture = p_fresh.metallic_texture;
        r_m.metallic_channel = p_fresh.metallic_channel;
        if (p_from.metallic_authored || r_m.metallic == defaults.metallic) r_m.metallic = p_fresh.metallic;
    }
    if (p_fresh.ao_texture.valid() || !r_m.ao_texture.valid()) {
        r_m.ao_texture = p_fresh.ao_texture;
        r_m.ao_channel = p_fresh.ao_channel;
        r_m.ao_scale = p_fresh.ao_scale;
    }
}

static void _update_model(const MaterialAsset& p_fresh, MaterialAsset& r_m)
{
    if (r_m.shading_model == ShadingModel::DEFAULT_LIT) r_m.shading_model = p_fresh.shading_model;
    if (r_m.shading_model != p_fresh.shading_model) return;
    const MaterialParams defaults;
    const auto fill = [&](auto MaterialParams::* p_field) {
        if (r_m.*p_field == defaults.*p_field) r_m.*p_field = p_fresh.*p_field;
    };
    fill(&MaterialParams::iris_color);
    fill(&MaterialParams::iris_center_u);
    fill(&MaterialParams::iris_center_v);
    fill(&MaterialParams::iris_radius);
    fill(&MaterialParams::flow_texture);
    fill(&MaterialParams::anisotropy_texture);
    fill(&MaterialParams::hair_specular);
    fill(&MaterialParams::hair_backlight);
    fill(&MaterialParams::hair_strips);
    fill(&MaterialParams::cast_shadows);
    fill(&MaterialParams::scatter_radius);
    fill(&MaterialParams::translucency);
    fill(&MaterialParams::face_mask_texture);
    fill(&MaterialParams::wrinkle_texture);
    fill(&MaterialParams::backlight_texture);
}

static FreshMaterial _build_material(const std::vector<TextureCooker::Job>& p_textures, const aiMaterial* p_mat, const SlotMaps& p_maps)
{
    FreshMaterial fresh;
    MaterialAsset& m = fresh.material;
    material_kind_apply(p_maps.kind, m);
    int mode = 0;
    if (p_maps.gltf && p_mat->Get(AI_MATKEY_SHADING_MODEL, mode) == AI_SUCCESS && mode == aiShadingMode_Unlit) m.shading_model = ShadingModel::UNLIT;
    int two_sided = 0;
    if (p_mat->Get(AI_MATKEY_TWOSIDED, two_sided) == AI_SUCCESS) m.two_sided = two_sided != 0;
    m.alpha_mode = p_maps.alpha_mode;
    m.alpha_cutoff = p_maps.alpha_cutoff;
    m.mask_channel = p_maps.mask_channel;
    m.color = _base_color(p_mat);
    if (m.alpha_mode == AlphaMode::BLEND) m.opacity = p_maps.opacity_factor;
    if (m.alpha_mode != AlphaMode::NONE) m.mask_texture = _texture_guid(p_textures, p_maps.opacity.source.empty() ? p_maps.base : p_maps.opacity);
    m.base_color_texture = _texture_guid(p_textures, p_maps.base);
    m.flow_texture = _texture_guid(p_textures, p_maps.flow);
    if (m.shading_model == ShadingModel::HAIR) m.anisotropy_texture = _texture_guid(p_textures, p_maps.anisotropy);
    m.hair_strips = p_maps.strips && m.flow_texture.valid() && m.base_color_texture.valid();
    m.backlight_texture = _texture_guid(p_textures, p_maps.backlight);
    m.face_mask_texture = _texture_guid(p_textures, p_maps.face_mask);
    m.wrinkle_texture = _texture_guid(p_textures, p_maps.wrinkle);
    m.two_sided |= m.shading_model == ShadingModel::FOLIAGE;
    _build_surface(p_textures, p_mat, p_maps, fresh);

    const bool white = std::min({ m.color.x, m.color.y, m.color.z }) >= COLOR_WHITE_MIN;
    if (m.shading_model == ShadingModel::EYE) {
        if (!m.base_color_texture.valid()) m.iris_color = DEFAULT_IRIS_COLOR;
        else material_iris_find(p_maps.base.source, m);
    } else if (m.shading_model == ShadingModel::HAIR) {
        if (m.base_color_texture.valid() && material_image_is_black(p_maps.base.source)) m.base_color_texture = {};
        if (white && !m.hair_strips && (m.flow_texture.valid() || !m.base_color_texture.valid())) {
            m.color = p_maps.kind == MaterialKind::BROW ? DEFAULT_BROW_COLOR : p_maps.kind == MaterialKind::LASH ? DEFAULT_LASH_COLOR : DEFAULT_HAIR_COLOR;
            if (m.base_color_texture.valid()) material_image_color(p_maps.base.source, m.color);
        }
    }
    return fresh;
}

static std::vector<Guid> _import_materials(const ModelCooker::Job& p_job, const aiScene* p_scene, const std::vector<uint32_t>& p_slots, const std::vector<SlotMaps>& p_maps, const std::vector<TextureCooker::Job>& p_textures)
{
    struct Existing {
        MaterialAsset material;
        std::filesystem::path path;
        bool taken = false;
    };

    const std::string source = p_job.source.generic_string();
    std::vector<Existing> existing;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(p_job.dst_dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (it->path().extension() != ".material") continue;
        MaterialAsset m;
        if (m.load(it->path()) == Error::OK && m.import.source == source) existing.push_back({ m, it->path() });
    }

    std::vector<Guid> out(p_slots.size());
    for (uint32_t s = 0; s < (uint32_t)p_slots.size(); ++s) {
        const aiMaterial* mat = p_scene->mMaterials[p_slots[s]];
        aiString ai_name;
        mat->Get(AI_MATKEY_NAME, ai_name);
        const std::string original = ai_name.C_Str();

        bool reused = false;
        for (Existing& e : existing) {
            if (e.taken || e.material.import.name != original) continue;
            e.taken = true;
            out[s] = e.material.guid;
            if (p_job.settings.update_materials) {
                const FreshMaterial built = _build_material(p_textures, mat, p_maps[s]);
                const MaterialAsset& fresh = built.material;
                MaterialAsset& m = e.material;
                const auto imported = [&](Guid p_guid) { return std::any_of(p_textures.begin(), p_textures.end(), [&](const TextureCooker::Job& p_tex) { return p_tex.guid == p_guid; }); };
                if (m.shading_model != ShadingModel::HAIR || m.color == MaterialParams{}.color) m.color = fresh.color;
                m.opacity = fresh.opacity;
                m.two_sided = fresh.two_sided;
                if (fresh.base_color_texture.valid() || (fresh.shading_model == ShadingModel::HAIR && imported(m.base_color_texture))) m.base_color_texture = fresh.base_color_texture;
                _update_surface(built, m);
                _update_model(fresh, m);
                const bool custom_mask = m.mask_texture.valid() && !fresh.mask_texture.valid() && !imported(m.mask_texture);
                if (!custom_mask) {
                    m.alpha_mode = fresh.alpha_mode;
                    m.alpha_cutoff = fresh.alpha_cutoff;
                    m.mask_texture = fresh.mask_texture;
                    m.mask_channel = fresh.mask_channel;
                }
                if (m.save(p_job.session->stage(*p_job.project, e.path, m.guid, false, false).asset) != Error::OK) {
                    log_write("ModelCooker: failed to write '%s'.", e.path.string().c_str());
                    p_job.session->unstage(e.path);
                }
            }
            reused = true;
            break;
        }
        if (reused) continue;

        const std::string name = _material_file_name(original, s);
        std::filesystem::path dst;
        for (uint32_t i = 0;; ++i) {
            const std::string candidate = i == 0 ? name : name + " " + std::to_string(i);
            dst = p_job.dst_dir / std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(candidate.data()), candidate.size())).concat(".material");
            if (!std::filesystem::exists(dst, ec) && !p_job.session->staged_exists(dst)) break;
        }

        MaterialAsset m = _build_material(p_textures, mat, p_maps[s]).material;
        m.guid = Guid::generate();
        m.import.source = source;
        m.import.name = original;
        if (m.save(p_job.session->stage(*p_job.project, dst, m.guid, false, false).asset) != Error::OK) {
            log_write("ModelCooker: failed to write '%s'.", dst.string().c_str());
            p_job.session->unstage(dst);
            continue;
        }
        out[s] = m.guid;
    }
    return out;
}

struct ImportLocation
{
    std::filesystem::path folder;
    std::filesystem::path mesh_asset;
};

static ImportLocation _import_location(const std::filesystem::path& p_dst_dir, const std::filesystem::path& p_src, const std::wstring& p_name)
{
    const std::wstring stem = p_name.empty() ? p_src.stem().wstring() : p_name;
    std::error_code ec;
    for (uint32_t i = 0;; ++i) {
        ImportLocation loc;
        loc.folder = p_dst_dir / (i == 0 ? stem : stem + L" " + std::to_wstring(i));
        loc.mesh_asset = loc.folder / (stem + L".mesh");
        if (!std::filesystem::exists(loc.folder, ec)) return loc;

        for (auto it = std::filesystem::directory_iterator(loc.folder, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
            if (it->path().extension() != ".mesh") continue;
            MeshCooker::CookSettings settings;
            std::filesystem::path source;
            if (!MeshCooker::load_settings(it->path(), settings, source) || source.generic_string() != p_src.generic_string()) continue;
            loc.mesh_asset = it->path();
            return loc;
        }
    }
}

bool ModelCooker::_import_skeleton(const Job& p_job, const aiScene* p_scene, Skeleton& r_skeleton)
{
    r_skeleton = {};
    if (!SkeletonCooker::build(p_scene, p_job.settings.mesh_settings, r_skeleton)) return false;
    r_skeleton.guid = p_job.mesh_guid;
    return true;
}

uint32_t ModelCooker::_import_animations(const Job& p_job, const aiScene* p_scene, const std::filesystem::path& p_dir, Guid p_skeleton, bool p_notify)
{
    Skeleton built;
    const bool known = p_skeleton.valid() && SkeletonCooker::build(p_scene, p_job.settings.mesh_settings, built);
    const std::wstring stem = p_job.settings.name.empty() ? p_job.source.stem().wstring() : p_job.settings.name;
    uint32_t imported = 0;
    for (uint32_t a = 0; a < p_scene->mNumAnimations; a++) {
        if (p_job.session->step().cancelled()) break;
        const aiAnimation* anim = p_scene->mAnimations[a];
        Skeleton found;
        const Skeleton* skeleton = known ? &built : nullptr;
        Guid skeleton_guid = known ? p_skeleton : Guid{};
        if (!skeleton) {
            skeleton_guid = AnimationCooker::find_skeleton(*p_job.project, anim, found);
            if (skeleton_guid.valid()) skeleton = &found;
        }

        AnimationAsset clip;
        if (!AnimationCooker::build(p_scene, anim, p_job.settings.mesh_settings, skeleton, clip)) {
            log_write("ModelCooker: animation '%s' has no usable tracks.", anim->mName.C_Str());
            continue;
        }
        clip.skeleton = skeleton_guid;
        if (!skeleton_guid.valid()) log_write("ModelCooker: no skeleton matches the bones of animation '%s'. Import the character first.", anim->mName.C_Str());

        const std::wstring suffix = std::filesystem::path((const char8_t*)_file_safe(anim->mName.C_Str()).c_str()).wstring();
        const std::filesystem::path dst = p_dir / ((p_scene->mNumAnimations > 1 && !suffix.empty() ? stem + L"_" + suffix : stem) + L".anim");
        AnimationCooker::Job job;
        job.source = p_job.source;
        job.clip = anim->mName.C_Str();
        job.translation = p_job.settings.mesh_settings.translation;
        job.rotation = p_job.settings.mesh_settings.rotation;
        job.scale = p_job.settings.mesh_settings.scale;
        std::error_code ec;
        if (std::filesystem::exists(dst, ec)) AnimationCooker::read_authored(dst, clip);
        clip_analyze(clip, skeleton, AnimationCooker::asset_name(dst));
        std::filesystem::path content_bin;
        if (AssetImportTracker::resolve_import(*p_job.project, AssetType::ANIMATION, dst, clip.guid, content_bin) != Error::OK) {
            log_write("ModelCooker: '%s' exists and is not an animation.", dst.string().c_str());
            continue;
        }
        const ImportSession::Staged staged = p_job.session->stage(*p_job.project, dst, clip.guid, true, p_notify);
        job.dst_anim_asset = staged.asset;
        job.content_bin = staged.content_bin;
        AnimationCooker::read_source_curves(p_job.source, job.clip, clip.duration, clip.frame_count, job.source_curves);
        if (AnimationCooker::cook(job, clip) != Error::OK) {
            p_job.session->unstage(dst);
            continue;
        }
        imported++;
    }
    return imported;
}

struct CollisionPlan
{
    bool cook = false;
    CollisionSettings settings;
    Collision data;
};

static CollisionPlan _plan_collision(const ModelCooker::Job& p_job, const aiScene* p_scene)
{
    CollisionPlan plan;
    plan.settings = CollisionSettings{};
    bool skinned = false;
    for (uint32_t m = 0; m < p_scene->mNumMeshes && !skinned; m++) skinned = p_scene->mMeshes[m]->mNumBones > 0;
    if (skinned) plan.settings.type = CollisionType::NONE;
    if (collision_settings_empty(plan.settings)) return plan;
    plan.cook = CollisionCooker::build(p_scene, plan.settings, MeshCooker::import_matrix(p_job.settings.mesh_settings), plan.data);
    return plan;
}

Error ModelCooker::_import(const Job& p_job)
{
    using enum Error;
    ImportSession& session = *p_job.session;
    const ImportStep root = session.step();

    Assimp::Importer importer;
    AssimpImportProgress* read_progress = new AssimpImportProgress();
    read_progress->step = root.sub(0.0f, READ_END);
    importer.SetProgressHandler(read_progress);
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
    const aiScene* scene = importer.ReadFile(p_job.source.string(), MeshCooker::import_flags());
    if (root.cancelled()) return CANCELED;
    if (!scene) {
        log_write("ModelCooker: assimp failed for %s (%s)", p_job.source.string().c_str(), importer.GetErrorString());
        return FAILED;
    }
    fbx_to_meters(scene);
    if (scene->mNumMeshes == 0) {
        if (p_job.reimport || scene->mNumAnimations == 0) {
            log_write("ModelCooker: '%s' contains no mesh.", p_job.source.string().c_str());
            return FAILED;
        }
        const uint32_t imported = _import_animations(p_job, scene, p_job.anim_dir, {}, true);
        if (root.cancelled()) return CANCELED;
        root.report(1.0f);
        return imported ? OK : FAILED;
    }

    const std::vector<uint32_t> slots = MeshCooker::material_slots(scene);
    std::vector<Guid> assigned;
    Guid existing_guid;
    std::error_code ec;
    if (std::filesystem::exists(p_job.dst_mesh_asset, ec)) mesh_asset_materials(p_job.dst_mesh_asset, existing_guid, assigned);
    assigned.resize(slots.size());
    const bool missing = std::any_of(assigned.begin(), assigned.end(), [](Guid g) { return !g.valid(); });
    const bool generate = p_job.settings.mesh_settings.generate_materials && (missing || p_job.settings.update_materials);

    std::vector<SlotMaps> maps;
    std::vector<TextureCooker::Job> textures;
    std::vector<std::filesystem::path> texture_finals;
    MapSource source{ scene, p_job.source, p_job.source.parent_path(), p_job.project->editor_dir / EMBEDDED_DIR / p_job.mesh_guid.to_string() };
    for (uint32_t i = 0; i < scene->mNumMeshes; i++) source.character |= scene->mMeshes[i]->mNumBones > 0;
    std::vector<uint8_t> hair_slots;
    for (uint32_t index : slots) {
        const aiMaterial* material = scene->mMaterials[index];
        const MapRef base = _find_map(material, { aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE }, TextureUsage::COLOR, source);
        hair_slots.push_back(_material_kind(material, base.source, source) == MaterialKind::HAIR ? 1 : 0);
    }
    if (generate) {
        source.images = material_images_near(source.dir);
        for (uint32_t index : slots) maps.push_back(_resolve_maps(scene->mMaterials[index], source));
        textures = _texture_jobs(p_job, maps, texture_finals);
    }

    std::vector<MeshCooker::HairMask> hair_masks(slots.size());
    for (size_t i = 0; i < slots.size(); i++) {
        if (!hair_slots[i]) continue;
        if (!generate && source.images.empty()) source.images = material_images_near(source.dir);
        const SlotMaps slot = generate ? maps[i] : _resolve_maps(scene->mMaterials[slots[i]], source);
        if (slot.alpha_mode != AlphaMode::MASKED) continue;
        hair_masks[i] = { slot.opacity.source.empty() ? slot.base.source : slot.opacity.source, (uint32_t)slot.mask_channel, slot.alpha_cutoff, slot.strips };
    }

    std::vector<uint64_t> tex_cost(textures.size());
    const uint64_t mesh_cost = std::max<uint64_t>(_scene_triangles(scene) * MESH_COST_PER_TRI, 1);
    uint64_t total_cost = mesh_cost;
    for (size_t i = 0; i < textures.size(); i++) total_cost += tex_cost[i] = TextureCooker::cost(textures[i].source, textures[i].settings);
    const float work_span = 1.0f - READ_END - SAVE_SHARE;
    float at = READ_END;
    auto next_step = [&](uint64_t p_cost) {
        const float from = at;
        at += work_span * (float)((double)p_cost / (double)total_cost);
        return root.sub(from, at);
    };

    for (size_t i = 0; i < textures.size(); i++) {
        TextureCooker::Job& tex = textures[i];
        tex.step = next_step(tex_cost[i]);
        const Error err = TextureCooker::_cook(tex);
        if (root.cancelled()) return CANCELED;
        if (err == OK) continue;
        log_write("ModelCooker: failed to cook texture '%s'.", tex.source.string().c_str());
        session.unstage(texture_finals[i]);
        tex.guid = {};
    }
    if (generate) {
        const std::vector<Guid> imported = _import_materials(p_job, scene, slots, maps, textures);
        for (size_t s = 0; s < imported.size() && s < assigned.size(); ++s) {
            if (!assigned[s].valid()) assigned[s] = imported[s];
        }
    }

    CollisionPlan collision = _plan_collision(p_job, scene);
    MeshCooker::Job mesh;
    mesh.source = p_job.source;
    Skeleton skeleton_data;
    if (_import_skeleton(p_job, scene, skeleton_data)) mesh.skeleton_data = &skeleton_data;
    if (collision.cook) mesh.collision = collision.data.to_payload();
    mesh.guid = p_job.mesh_guid;
    mesh.settings = p_job.settings.mesh_settings;
    mesh.settings.collision = collision.settings;
    mesh.materials = assigned;
    mesh.hair_slots = std::move(hair_slots);
    mesh.hair_masks = std::move(hair_masks);
    const ImportSession::Staged mesh_staged = session.stage(*p_job.project, p_job.dst_mesh_asset, p_job.mesh_guid, true, true);
    mesh.dst_mesh_asset = mesh_staged.asset;
    mesh.content_bin = mesh_staged.content_bin;
    mesh.step = next_step(mesh_cost);
    if (const Error err = MeshCooker::cook_scene(mesh, scene); err != OK) return err;
    if (!p_job.reimport) _import_animations(p_job, scene, p_job.dst_dir, mesh.skeleton_data ? p_job.mesh_guid : Guid{}, false);

    root.report(1.0f);
    return OK;
}

void ModelCooker::import_async(EditorContext& ctx, const std::filesystem::path& p_src, const std::filesystem::path& p_dst_dir, const Settings& p_settings)
{
    const ImportLocation loc = _import_location(p_dst_dir, p_src, p_settings.name);

    Job job;
    job.project = ctx.project;
    job.source = p_src;
    job.dst_dir = loc.folder;
    job.anim_dir = p_dst_dir;
    job.settings = p_settings;
    job.dst_mesh_asset = loc.mesh_asset;

    std::filesystem::path mesh_content_bin;
    if (AssetImportTracker::resolve_import(*ctx.project, AssetType::MESH, job.dst_mesh_asset, job.mesh_guid, mesh_content_bin) != Error::OK) {
        log_write("Model import failed: %s", p_src.string().c_str());
        return;
    }
    _launch(ctx, job, job.dst_dir);
}

Error ModelCooker::_launch(EditorContext& ctx, Job& r_job, const std::filesystem::path& p_session_dst)
{
    std::shared_ptr<ImportSession> session = ctx.imports->begin(*ctx.project, p_session_dst);
    if (!session) return Error::FAILED;
    r_job.session = session.get();
    job_system().run_background_owned([job = r_job, session]{
        session->finish(ModelCooker::_import(job));
    }, nullptr, "Model Import");
    return Error::OK;
}

Error ModelCooker::reimport(EditorContext& ctx, const std::filesystem::path& p_mesh_asset, const Settings* p_override)
{
    using enum Error;
    const AssetInfo info = read_asset_info(p_mesh_asset);
    if (!info.valid() || info.type != AssetType::MESH) return FAILED;

    Job job;
    std::filesystem::path source;
    if (!MeshCooker::load_settings(p_mesh_asset, job.settings.mesh_settings, source)) {
        log_write("Reimport failed: '%s' has no import source.", p_mesh_asset.filename().string().c_str());
        return FAILED;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source, ec)) {
        log_write("Reimport failed: source '%s' no longer exists.", source.string().c_str());
        return FAILED;
    }

    const std::filesystem::path folder = p_mesh_asset.parent_path();
    job.project = ctx.project;
    job.source = source;
    job.dst_dir = folder;
    job.anim_dir = folder.parent_path();
    job.dst_mesh_asset = p_mesh_asset;
    job.mesh_guid = info.guid;
    job.settings.name = p_mesh_asset.stem().wstring();
    job.reimport = true;
    if (p_override) {
        job.settings.mesh_settings = p_override->mesh_settings;
        job.settings.update_materials = p_override->update_materials;
    }

    if (_launch(ctx, job, p_mesh_asset) != OK) return FAILED;
    log_write("Reimporting '%s' from '%s'.", p_mesh_asset.filename().string().c_str(), source.string().c_str());
    return OK;
}

}
