#include <core/terrain/terrain_source.h>
#include <core/assets/asset_common.h>
#include <core/scene/scene.h>
#include <algorithm>
#include <cmath>
#include <fstream>

namespace hh {

template <typename T>
static bool _read_block(std::ifstream& r_in, uint64_t p_offset, uint64_t p_bytes, std::vector<T>& r_out)
{
    r_out.resize((size_t)(p_bytes / sizeof(T)));
    r_in.seekg((std::streamoff)p_offset);
    r_in.read(reinterpret_cast<char*>(r_out.data()), (std::streamsize)p_bytes);
    return (bool)r_in;
}

Error TerrainSource::open(Guid p_guid, const std::filesystem::path& p_path)
{
    using enum Error;
    close();
    std::ifstream in(p_path, std::ios::binary);
    if (!in) return FAILED;
    AssetHeader ah{};
    in.read(reinterpret_cast<char*>(&ah), sizeof(ah));
    if (!in || ah.magic != BCON_MAGIC || ah.type != AssetType::TERRAIN) return FAILED;
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in || header.format_version != TERRAIN_FORMAT_VERSION || header.tile_quads != TERRAIN_TILE_QUADS || header.lod_count != TERRAIN_LOD_COUNT || header.apron != TERRAIN_APRON) return FAILED;
    if (header.tiles_x == 0 || header.tiles_y == 0 || header.bounds_nodes != terrain_bounds_nodes()) return FAILED;

    std::vector<uint16_t> b, c;
    std::vector<TerrainTileEntry> d;
    if (!_read_block(in, header.bounds_offset, header.bounds_size, b)) return FAILED;
    if (!_read_block(in, header.coarse_offset, header.coarse_size, c)) return FAILED;
    if (!_read_block(in, header.directory_offset, header.directory_size, d)) return FAILED;
    if (d.size() != tile_count()) return FAILED;

    guid = p_guid;
    path = p_path;
    bounds = std::move(b);
    coarse = std::move(c);
    tiles = std::move(d);
    uint64_t offset = 0;
    uint32_t base = 0;
    for (uint32_t l = 0; l < TERRAIN_LOD_COUNT; l++) {
        lod_offsets[l] = offset;
        offset += (uint64_t)terrain_lod_samples(l) * terrain_lod_samples(l) * sizeof(uint16_t);
        bounds_level_base[l] = base;
        base += (1u << l) * (1u << l);
    }
    return OK;
}

void TerrainSource::close()
{
    guid = {};
    path.clear();
    header = {};
    bounds.clear();
    coarse.clear();
    tiles.clear();
}

vec3 TerrainSource::origin() const
{
    return vec3(-0.5f * (float)(header.samples_x - 1) * header.spacing, 0.0f, -0.5f * (float)(header.samples_y - 1) * header.spacing);
}

void TerrainSource::node_range(uint32_t p_tile, uint32_t p_level, uint32_t p_i, uint32_t p_j, float& r_min, float& r_max) const
{
    const uint16_t* node = bounds.data() + 2 * ((size_t)p_tile * header.bounds_nodes + bounds_level_base[p_level] + p_j * (1u << p_level) + p_i);
    r_min = height_meters(node[0]);
    r_max = height_meters(node[1]);
}

bool TerrainSource::read_lod(uint32_t p_tile, uint32_t p_lod, uint16_t* r_samples) const
{
    if (p_tile >= tiles.size() || p_lod >= TERRAIN_LOD_COUNT) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    const uint64_t bytes = (uint64_t)terrain_lod_samples(p_lod) * terrain_lod_samples(p_lod) * sizeof(uint16_t);
    in.seekg((std::streamoff)(tiles[p_tile].offset + lod_offsets[p_lod]));
    in.read(reinterpret_cast<char*>(r_samples), (std::streamsize)bytes);
    return (bool)in;
}

}
