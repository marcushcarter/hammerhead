#include <editor/assets/human_library.h>
#include <core/assets/asset_common.h>
#include <core/assets/mesh.h>
#include <core/io/file_io.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <editor/application/editor_context.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/builtin_meshes.h>
#include <editor/assets/human_shapes.h>
#include <core/base/jobs.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

namespace hh {

struct HumanSlot
{
    ShadingModel model;
    vec3 color;
    float roughness;
    float scatter_radius;
    float translucency;
    Guid color_texture;
    Guid normal_texture;
    float pore_tiles;
};

static constexpr vec3 SKIN_COLOR = vec3(0.80f, 0.62f, 0.53f);

static constexpr HumanSlot SLOTS[] = {
    { ShadingModel::SKIN, SKIN_COLOR, 0.48f, 8.5f, 1.0f, {}, {}, 9.0f },
    { ShadingModel::SKIN, SKIN_COLOR, 0.48f, 8.5f, 1.0f, BuiltinMeshes::HUMAN_MOUTH_LINING, {}, 14.0f },
    { ShadingModel::SKIN, vec3(1.0f), 0.30f, 5.0f, 0.0f, BuiltinMeshes::HUMAN_MOUTH_COLOR, BuiltinMeshes::HUMAN_MOUTH_NORMAL, 0.0f },
    { ShadingModel::SKIN, vec3(1.0f), 0.25f, 5.0f, 0.0f, BuiltinMeshes::HUMAN_TEETH_COLOR, BuiltinMeshes::HUMAN_TEETH_NORMAL, 0.0f },
    { ShadingModel::SKIN, SKIN_COLOR, 0.48f, 8.5f, 1.0f, {}, {}, 65.0f },
    { ShadingModel::EYE, vec3(1.0f), 0.5f, 8.5f, 1.0f, BuiltinMeshes::HUMAN_IRIS, {}, 0.0f },
};

static_assert(std::size(BuiltinMeshes::HUMAN_IRISES) == HumanEyes::PATTERN_COUNT);

static Guid _material_guid(Guid p_human, size_t p_slot)
{
    uint64_t z = p_human.value + (p_slot + 1) * 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return Guid{ z ? z : p_slot + 1 };
}

static bool _mesh_current(const std::filesystem::path& p_bin, const HumanAsset& p_asset)
{
    AssetHeader ah{};
    MeshPayloadHeader header{};
    std::ifstream f(p_bin, std::ios::binary);
    if (!f.read(reinterpret_cast<char*>(&ah), sizeof(ah)) || !f.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
    if (ah.magic != BCON_MAGIC || ah.type != AssetType::MESH || ah.version != MESH_VERSION || ah.guid != p_asset.guid || header.source_revision != BuiltinMeshes::HUMAN_REVISION || header.source_shape != HumanShapes::hash(p_asset)) return false;
    f.close();
    std::vector<Guid> materials;
    return mesh_read_materials(p_bin, materials) && materials == HumanLibrary::slots(p_asset.guid);
}

static bool _stamp_mesh(const std::filesystem::path& p_bin, Guid p_human)
{
    std::vector<uint8_t> bytes = read_file(BuiltinMeshes::human_bin());
    const size_t rig_at = sizeof(AssetHeader) + sizeof(MeshPayloadHeader);
    if (bytes.size() < rig_at + sizeof(MeshRigHeader)) return false;
    AssetHeader ah;
    MeshPayloadHeader header;
    MeshRigHeader rig;
    std::memcpy(&ah, bytes.data(), sizeof(ah));
    std::memcpy(&header, bytes.data() + sizeof(ah), sizeof(header));
    std::memcpy(&rig, bytes.data() + rig_at, sizeof(rig));
    if (ah.type != AssetType::MESH || ah.version != MESH_VERSION || !(header.flags & (uint32_t)MeshFlags::SKINNED)) return false;
    ah.guid = p_human;
    header.source_revision = BuiltinMeshes::HUMAN_REVISION;
    rig.skeleton = p_human;
    std::memcpy(bytes.data(), &ah, sizeof(ah));
    std::memcpy(bytes.data() + sizeof(ah), &header, sizeof(header));
    std::memcpy(bytes.data() + rig_at, &rig, sizeof(rig));
    std::error_code ec;
    std::filesystem::create_directories(p_bin.parent_path(), ec);
    return write_file_atomic(p_bin, bytes.data(), bytes.size()) && mesh_write_materials(p_bin, HumanLibrary::slots(p_human));
}

std::vector<Guid> HumanLibrary::slots(Guid p_human)
{
    std::vector<Guid> guids;
    for (size_t i = 0; i < std::size(SLOTS); i++) guids.push_back(_material_guid(p_human, i));
    return guids;
}

std::vector<Material> HumanLibrary::materials(const HumanAsset& p_asset)
{
    std::vector<Material> out;
    for (size_t i = 0; i < std::size(SLOTS); i++) {
        const HumanSlot& s = SLOTS[i];
        Material& m = out.emplace_back();
        m.guid = _material_guid(p_asset.guid, i);
        m.shading_model = s.model;
        m.color = s.color;
        m.roughness = s.roughness;
        m.scatter_radius = s.scatter_radius;
        m.translucency = s.translucency;
        m.base_color_texture = s.color_texture;
        m.normal_texture = s.normal_texture;
        if (i == 0) {
            m.face_mask_texture = BuiltinMeshes::HUMAN_FACE_MASK;
            m.skin_texture = BuiltinMeshes::HUMAN_SKIN_MAP;
            m.normal_texture = BuiltinMeshes::HUMAN_SKIN_NORMAL;
        }
        if (s.pore_tiles > 0.0f) {
            m.pore_texture = BuiltinMeshes::HUMAN_PORES;
            m.pore_tiles = s.pore_tiles;
        }
        if (s.model != ShadingModel::EYE) continue;
        m.cast_shadows = false;
        const HumanEyes& eyes = p_asset.eyes;
        m.base_color_texture = BuiltinMeshes::HUMAN_IRISES[eyes.pattern];
        m.color = eyes.white_color;
        m.iris_color = eyes.outer_color;
        m.iris_inner_color = eyes.inner_color;
        m.iris_blend = eyes.blend;
        m.iris_size = eyes.iris_size;
        m.iris_ring = eyes.ring;
        m.iris_ring_softness = eyes.ring_softness;
        m.pupil_size = eyes.pupil_size;
        m.iris_depth = 0.56f;
        m.cornea_bulge = 1.0f;
        m.cornea_roughness = 0.02f;
        m.sclera_roughness = 0.05f;
        m.vein_softness = 1.0f - eyes.veins;
    }
    return out;
}

void HumanLibrary::set_materials(RenderResources& r_resources, const HumanAsset& p_asset)
{
    for (const Material& m : materials(p_asset)) r_resources.materials.set(m);
}

bool HumanLibrary::cooked(const Project& p_project, const HumanAsset& p_asset)
{
    AssetHeader ah{};
    for (const HumanTexture& t : BuiltinMeshes::HUMAN_TEXTURES) if (!read_asset_header(p_project.content_path(t.guid), ah) || ah.type != AssetType::TEXTURE) return false;
    return _mesh_current(p_project.content_path(p_asset.guid), p_asset);
}

bool HumanLibrary::_cook_mesh(const std::filesystem::path& p_bin, const HumanAsset& p_asset)
{
    if (HumanShapes::hash(p_asset) == 0) return _stamp_mesh(p_bin, p_asset.guid);
    return HumanShapes::get().build(p_asset, p_bin) && mesh_write_materials(p_bin, slots(p_asset.guid));
}

HumanLibrary::Cook HumanLibrary::cook(const Project& p_project, const HumanAsset& p_asset, bool p_textures)
{
    bool changed = false;
    const std::filesystem::path bin = p_project.content_path(p_asset.guid);
    if (!_mesh_current(bin, p_asset)) {
        if (!_cook_mesh(bin, p_asset)) return Cook::FAILED;
        changed = true;
    }
    if ((p_textures && !_cook_textures(p_project, changed)) || !_cook_materials(p_project, p_asset, changed)) return Cook::FAILED;
    return changed ? Cook::COOKED : Cook::CURRENT;
}

bool HumanLibrary::_cook_textures(const Project& p_project, bool& r_changed)
{
    for (const HumanTexture& t : BuiltinMeshes::HUMAN_TEXTURES) {
        if (stop) return false;
        const std::filesystem::path bin = p_project.content_path(t.guid);
        const std::vector<uint8_t> source = read_file(BuiltinMeshes::human_texture_bin(t));
        if (source.empty() || source == read_file(bin)) continue;
        std::error_code ec;
        std::filesystem::create_directories(bin.parent_path(), ec);
        if (!write_file_atomic(bin, source.data(), source.size())) return false;
        r_changed = true;
    }
    return true;
}

bool HumanLibrary::_cook_materials(const Project& p_project, const HumanAsset& p_asset, bool& r_changed)
{
    for (const Material& m : materials(p_asset)) {
        const std::filesystem::path path = p_project.content_path(m.guid);
        Material current;
        if (current.load_cooked(path) == Error::OK && current == m) continue;
        if (m.save_cooked(path) != Error::OK) return false;
        r_changed = true;
    }
    return true;
}

HumanLibrary::Cook HumanLibrary::save(EditorContext& ctx, const HumanAsset& p_asset)
{
    if (!ctx.project) return Cook::FAILED;
    bool changed = false;
    if (!_textures_current && !_cook_textures(*ctx.project, changed)) return Cook::FAILED;
    _textures_current = true;
    if (!_cook_materials(*ctx.project, p_asset, changed)) return Cook::FAILED;
    const bool building = _build && _build->asset.guid == p_asset.guid;
    if (building || !_mesh_current(ctx.project->content_path(p_asset.guid), p_asset)) _queue.insert_or_assign(p_asset.guid, p_asset);
    else _queue.erase(p_asset.guid);
    return changed ? Cook::COOKED : Cook::CURRENT;
}

void HumanLibrary::reset()
{
    states.clear();
    _queue.clear();
    _build.reset();
    _textures_current = false;
}

void HumanLibrary::unload(RenderResources& r_resources, Guid p_human)
{
    r_resources.geometry.unload(p_human);
    r_resources.skeletons.unload(p_human);
    r_resources.mesh_slots.unload(p_human);
    for (const Guid m : slots(p_human)) r_resources.materials.unload(m);
}

HumanLibrary::State HumanLibrary::state(Guid p_human) const
{
    const auto it = states.find(p_human);
    return it == states.end() ? State::PENDING : it->second;
}

HumanLibrary::State HumanLibrary::_load(EditorContext& ctx, const HumanAsset& p_asset, bool p_replaced)
{
    const std::filesystem::path bin = ctx.project->content_path(p_asset.guid);
    const bool stale = p_replaced || !_mesh_current(bin, p_asset);
    if (cook(*ctx.project, p_asset, !_textures_current) == Cook::FAILED) return State::FAILED;
    _textures_current = true;

    RenderResources& resources = ctx.renderer->resources;
    if (stale) resources.geometry.unload(p_asset.guid);
    if (resources.geometry.find(p_asset.guid) == GeometryPool::INVALID_MESH) resources.geometry.load(p_asset.guid, bin);
    if (!resources.geometry.get(resources.geometry.find(p_asset.guid))) return State::FAILED;
    if (stale || !resources.skeletons.get(p_asset.guid)) resources.skeletons.load_mesh(p_asset.guid, bin);
    for (const HumanTexture& t : BuiltinMeshes::HUMAN_TEXTURES) if (!resources.textures.get(t.guid)) resources.textures.load(t.guid, ctx.project->content_path(t.guid));
    set_materials(resources, p_asset);
    resources.mesh_slots.set(p_asset.guid, p_asset.guid, slots(p_asset.guid));
    return State::READY;
}

void HumanLibrary::_tick_build(EditorContext& ctx)
{
    if (_build) {
        const State built = _build->state;
        if (built == State::PENDING) return;
        const Guid guid = _build->asset.guid;
        const std::filesystem::path bin = ctx.project->content_path(guid);
        std::error_code ec;
        if (!ctx.assets->find(guid) || _queue.contains(guid)) {
            std::filesystem::remove(_build->bin, ec);
        } else if (built == State::READY) {
            ctx.renderer->resources.geometry.unload(guid);
            std::filesystem::rename(_build->bin, bin, ec);
            if (ec && ++_build->tries < Build::MAX_TRIES) return;
            if (ec) std::filesystem::remove(_build->bin, ec);
            states[guid] = _load(ctx, _build->asset, true);
        } else {
            log_write("Human: couldn't build the body of %s.", guid.to_string().c_str());
            if (state(guid) != State::READY) states[guid] = State::FAILED;
        }
        _build.reset();
    }
    if (_queue.empty()) return;
    const BuiltinMeshes::State base = BuiltinMeshes::request_human();
    if (base == BuiltinMeshes::State::COOKING) return;
    const HumanAsset asset = _queue.begin()->second;
    _queue.erase(_queue.begin());
    if (base != BuiltinMeshes::State::READY) {
        if (state(asset.guid) != State::READY) states[asset.guid] = State::FAILED;
        return;
    }
    _build = std::make_shared<Build>();
    _build->asset = asset;
    _build->bin = ctx.project->content_path(asset.guid).replace_extension(".build");
    job_system().run_background_owned([build = _build] { build->state = _cook_mesh(build->bin, build->asset) ? State::READY : State::FAILED; }, nullptr, "Human Body");
}

void HumanLibrary::tick(EditorContext& ctx)
{
    if (!ctx.renderer || !ctx.project || !ctx.assets || ctx.assets->dirty) return;
    _tick_build(ctx);

    for (auto it = states.begin(); it != states.end();) {
        if (ctx.assets->find(it->first)) {
            ++it;
            continue;
        }
        unload(ctx.renderer->resources, it->first);
        _queue.erase(it->first);
        std::error_code ec;
        for (const Guid m : slots(it->first)) std::filesystem::remove(ctx.project->content_path(m), ec);
        it = states.erase(it);
    }

    const auto humans = ctx.assets->by_name.find(AssetType::HUMAN);
    if (humans == ctx.assets->by_name.end()) return;
    for (const Guid guid : humans->second) {
        if (states.contains(guid)) continue;
        const AssetRegistry::Entry* entry = ctx.assets->find(guid);
        HumanAsset asset;
        if (asset.load(entry->path) != Error::OK || asset.guid != guid) {
            log_write("Human: failed to load '%s'.", entry->path.string().c_str());
            states[guid] = State::FAILED;
            continue;
        }
        if (asset.base != HumanAsset::BASE) {
            log_write("Human: '%s' needs base human %u, this editor has %u.", entry->path.string().c_str(), asset.base, HumanAsset::BASE);
            states[guid] = State::FAILED;
            continue;
        }
        if (!cooked(*ctx.project, asset)) {
            const BuiltinMeshes::State base = BuiltinMeshes::request_human();
            if (base == BuiltinMeshes::State::FAILED) {
                states[guid] = State::FAILED;
                continue;
            }
            if (base != BuiltinMeshes::State::READY) return;
            if (HumanShapes::hash(asset) != 0 && !_mesh_current(ctx.project->content_path(guid), asset)) {
                _queue.insert_or_assign(guid, asset);
                states[guid] = State::PENDING;
                continue;
            }
        }
        const State loaded = _load(ctx, asset);
        if (loaded == State::FAILED) log_write("Human: couldn't build '%s'.", entry->path.string().c_str());
        states[guid] = loaded;
        return;
    }
}

}
