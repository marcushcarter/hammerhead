#include <core/assets/particle_asset.h>
#include <core/assets/asset_common.h>
#include <core/assets/particle_program.h>
#include <core/io/file_io.h>
#include <drivers/toml/toml_helpers.h>
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace hh {

const char* particle_shape_name(ParticleShape p_shape)
{
    return p_shape == ParticleShape::BENT_QUAD ? "Bent Quad" : "Quad";
}

const char* particle_facing_name(ParticleFacing p_facing)
{
    return p_facing == ParticleFacing::CAMERA ? "Camera" : "Free";
}

struct CookedParticle
{
    static constexpr uint32_t REVISION = 2;

    uint32_t revision;
    uint32_t shape;
    uint32_t facing;
    uint32_t segments;
    glm::vec2 size;
    glm::vec2 bend;
    glm::vec3 tint_a;
    glm::vec3 tint_b;
    float atlas_aspect;
    uint32_t cell_count;
    Guid material;
    uint64_t source_hash;
    uint32_t api;
    uint32_t spawn_words;
    uint32_t update_words;
    uint32_t _pad;
};
static_assert(sizeof(CookedParticle) == 96, "CookedParticle layout changed: raise REVISION");

static float _finite(float p_v, float p_fallback)
{
    return std::isfinite(p_v) ? p_v : p_fallback;
}

static void _read(toml::node_view<const toml::node> p_node, float* r_values, size_t p_count)
{
    const toml::array* a = p_node.as_array();
    if (!a || a->size() != p_count) return;
    for (size_t i = 0; i < p_count; ++i) r_values[i] = (float)(*a)[i].value_or((double)r_values[i]);
}

void ParticleAsset::sanitize()
{
    const ParticleAsset defaults;
    code.erase(0, std::min(code.find_first_not_of('\n'), code.size()));
    for (int i = 0; i < 2; ++i) {
        size[i] = std::clamp(_finite(size[i], defaults.size[i]), MIN_SIZE, MAX_SIZE);
        bend[i] = std::clamp(_finite(bend[i], defaults.bend[i]), -MAX_BEND_DEG, MAX_BEND_DEG);
    }
    if (size.x > size.y) std::swap(size.x, size.y);
    if (bend.x > bend.y) std::swap(bend.x, bend.y);
    segments = std::clamp(segments, 1u, MAX_SEGMENTS);
    atlas_aspect = std::clamp(_finite(atlas_aspect, 1.0f), 1.0f / 64.0f, 64.0f);
    for (ParticleCell& c : cells) {
        for (int i = 0; i < 2; ++i) {
            c.min[i] = std::clamp(_finite(c.min[i], 0.0f), 0.0f, 1.0f);
            c.max[i] = std::clamp(_finite(c.max[i], 1.0f), 0.0f, 1.0f);
            if (c.min[i] > c.max[i]) std::swap(c.min[i], c.max[i]);
        }
    }
    std::erase_if(cells, [](const ParticleCell& c) { return c.max.x - c.min.x < MIN_CELL * 0.5f || c.max.y - c.min.y < MIN_CELL * 0.5f; });
    if (cells.size() > MAX_CELLS) cells.resize(MAX_CELLS);
    for (int i = 0; i < 3; ++i) {
        tint_a[i] = std::clamp(_finite(tint_a[i], 1.0f), 0.0f, 1.0f);
        tint_b[i] = std::clamp(_finite(tint_b[i], 1.0f), 0.0f, 1.0f);
    }
}

Error ParticleAsset::load(const std::filesystem::path& p_path)
{
    using enum Error;
    toml::table tbl;
    try { tbl = toml::parse_file(p_path.string()); }
    catch (const toml::parse_error&) { return FAILED; }

    const toml::table& t = tbl;
    auto asset = t["asset"];
    if (asset_type_from_u32((uint32_t)asset["type"].value_or<int64_t>(0)) != AssetType::PARTICLE) return FAILED;

    *this = ParticleAsset{};
    guid = Guid::from_string(asset["guid"].value_or(std::string{}));
    auto s = t[asset_type_section(AssetType::PARTICLE)];
    const std::string shape_name = s["shape"].value_or(std::string(particle_shape_name(shape)));
    const std::string facing_name = s["facing"].value_or(std::string(particle_facing_name(facing)));
    for (uint8_t i = 0; i < (uint8_t)ParticleShape::COUNT; ++i) if (shape_name == particle_shape_name((ParticleShape)i)) shape = (ParticleShape)i;
    for (uint8_t i = 0; i < (uint8_t)ParticleFacing::COUNT; ++i) if (facing_name == particle_facing_name((ParticleFacing)i)) facing = (ParticleFacing)i;
    _read(s["size"], &size.x, 2);
    _read(s["bend"], &bend.x, 2);
    segments = (uint32_t)std::clamp<int64_t>(s["segments"].value_or<int64_t>(segments), 1, MAX_SEGMENTS);
    _read(s["tint_a"], &tint_a.x, 3);
    _read(s["tint_b"], &tint_b.x, 3);
    material = Guid::from_string(s["material"].value_or(std::string{}));
    code = s["code"].value_or(std::string{});
    std::erase(code, '\r');
    atlas_aspect = (float)s["atlas_aspect"].value_or((double)atlas_aspect);
    if (const toml::array* list = s["cells"].as_array()) {
        for (const toml::node& node : *list) {
            float v[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            _read(toml::node_view<const toml::node>(node), v, 4);
            cells.push_back({ glm::vec2(v[0], v[1]), glm::vec2(v[2], v[3]) });
        }
    }
    sanitize();
    return OK;
}

Error ParticleAsset::save(const std::filesystem::path& p_path) const
{
    using enum Error;
    toml::array list;
    for (const ParticleCell& c : cells) list.push_back(toml::array{ (double)c.min.x, (double)c.min.y, (double)c.max.x, (double)c.max.y });
    const toml::table tbl {
        { "asset", toml::table{
            { "version", (int64_t)ASSET_VERSION },
            { "guid", guid.to_string() },
            { "type", (int64_t)AssetType::PARTICLE } }},
        { std::string(asset_type_section(AssetType::PARTICLE)), toml::table{
            { "shape", particle_shape_name(shape) },
            { "facing", particle_facing_name(facing) },
            { "size", toml::array{ (double)size.x, (double)size.y } },
            { "bend", toml::array{ (double)bend.x, (double)bend.y } },
            { "segments", (int64_t)segments },
            { "tint_a", toml::array{ (double)tint_a.x, (double)tint_a.y, (double)tint_a.z } },
            { "tint_b", toml::array{ (double)tint_b.x, (double)tint_b.y, (double)tint_b.z } },
            { "material", material.valid() ? material.to_string() : std::string{} },
            { "code", code },
            { "atlas_aspect", (double)atlas_aspect },
            { "cells", std::move(list) } }},
    };
    return write_file_atomic(p_path, toml_text(tbl)) ? OK : FAILED;
}

Error ParticleAsset::load_cooked(const std::filesystem::path& p_path, ParticleProgram& r_program)
{
    using enum Error;
    AssetHeader header{};
    std::vector<uint8_t> payload;
    if (!read_cooked_asset(p_path, AssetType::PARTICLE, header, payload)) return FAILED;
    CookedParticle p{};
    if (payload.size() < sizeof(p)) return FAILED;
    std::memcpy(&p, payload.data(), sizeof(p));
    if (p.revision != CookedParticle::REVISION || p.shape >= (uint32_t)ParticleShape::COUNT || p.facing >= (uint32_t)ParticleFacing::COUNT || p.cell_count > MAX_CELLS) return FAILED;
    const size_t cells_size = p.cell_count * sizeof(ParticleCell);
    if (payload.size() != sizeof(p) + cells_size + ((uint64_t)p.spawn_words + p.update_words) * sizeof(uint32_t)) return FAILED;

    *this = ParticleAsset{};
    guid = header.guid;
    shape = (ParticleShape)p.shape;
    facing = (ParticleFacing)p.facing;
    segments = p.segments;
    size = p.size;
    bend = p.bend;
    tint_a = p.tint_a;
    tint_b = p.tint_b;
    atlas_aspect = p.atlas_aspect;
    material = p.material;
    cells.resize(p.cell_count);
    const uint8_t* at = payload.data() + sizeof(p);
    if (cells_size) std::memcpy(cells.data(), at, cells_size);
    at += cells_size;
    sanitize();

    r_program = {};
    if (p.api != ParticleProgram::API_VERSION || !p.spawn_words || !p.update_words) return OK;
    r_program.source_hash = p.source_hash;
    r_program.spawn.resize(p.spawn_words);
    r_program.update.resize(p.update_words);
    std::memcpy(r_program.spawn.data(), at, p.spawn_words * sizeof(uint32_t));
    std::memcpy(r_program.update.data(), at + p.spawn_words * sizeof(uint32_t), p.update_words * sizeof(uint32_t));
    return OK;
}

Error ParticleAsset::save_cooked(const std::filesystem::path& p_path, const ParticleProgram& p_program) const
{
    using enum Error;
    CookedParticle p{};
    p.revision = CookedParticle::REVISION;
    p.shape = (uint32_t)shape;
    p.facing = (uint32_t)facing;
    p.segments = segments;
    p.size = size;
    p.bend = bend;
    p.tint_a = tint_a;
    p.tint_b = tint_b;
    p.atlas_aspect = atlas_aspect;
    p.cell_count = (uint32_t)cells.size();
    p.material = material;
    if (!p_program.empty()) {
        p.source_hash = p_program.source_hash;
        p.api = ParticleProgram::API_VERSION;
        p.spawn_words = (uint32_t)p_program.spawn.size();
        p.update_words = (uint32_t)p_program.update.size();
    }
    std::vector<uint8_t> payload;
    const auto append = [&](const void* p_data, size_t p_size) { payload.insert(payload.end(), (const uint8_t*)p_data, (const uint8_t*)p_data + p_size); };
    append(&p, sizeof(p));
    append(cells.data(), cells.size() * sizeof(ParticleCell));
    append(p_program.spawn.data(), p.spawn_words * sizeof(uint32_t));
    append(p_program.update.data(), p.update_words * sizeof(uint32_t));
    return write_cooked_asset(p_path, AssetType::PARTICLE, guid, payload.data(), payload.size()) ? OK : FAILED;
}

bool ParticleAsset::cooked_current(const std::filesystem::path& p_path, const ParticleProgram& p_program) const
{
    ParticleAsset cooked;
    ParticleProgram program;
    if (cooked.load_cooked(p_path, program) != Error::OK) return false;
    cooked.code = code;
    return cooked == *this && program.source_hash == p_program.source_hash && program.empty() == p_program.empty();
}

}
