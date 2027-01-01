#include <core/terrain/terrain_source.h>
#include <core/assets/asset_common.h>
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
    if (header.tile_count > TERRAIN_MAX_TILES || header.coarse_lod != TERRAIN_COARSE_LOD || header.bounds_nodes != terrain_bounds_nodes() || header.height_step != TERRAIN_HEIGHT_STEP) return FAILED;

    std::vector<uint16_t> b, c;
    std::vector<TerrainTileEntry> d;
    if (!_read_block(in, header.bounds_offset, header.bounds_size, b)) return FAILED;
    if (!_read_block(in, header.coarse_offset, header.coarse_size, c)) return FAILED;
    if (!_read_block(in, header.directory_offset, header.directory_size, d)) return FAILED;
    if (d.size() != header.tile_count || b.size() != (size_t)header.tile_count * header.bounds_nodes * 2 || c.size() != (size_t)header.tile_count * terrain_coarse_samples()) return FAILED;
    for (const TerrainTileEntry& tile : d) {
        if (!terrain_cell_valid(tile.x, tile.z)) return FAILED;
    }

    guid = p_guid;
    path = p_path;
    bounds = std::move(b);
    coarse = std::move(c);
    tiles = std::move(d);
    for (uint32_t i = 0; i < tiles.size(); i++) cells[terrain_cell_index(tiles[i].x, tiles[i].z)] = i;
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
    cells.clear();
}

uint32_t TerrainSource::tile_at(int32_t p_x, int32_t p_z) const
{
    if (!terrain_cell_valid(p_x, p_z)) return NO_TILE;
    const auto it = cells.find(terrain_cell_index(p_x, p_z));
    return it == cells.end() ? NO_TILE : it->second;
}

void TerrainSource::node_range(uint32_t p_tile, uint32_t p_level, uint32_t p_i, uint32_t p_j, float& r_min, float& r_max) const
{
    const uint16_t* node = bounds.data() + 2 * ((size_t)p_tile * header.bounds_nodes + bounds_level_base[p_level] + p_j * (1u << p_level) + p_i);
    const float base = tile_base(p_tile);
    r_min = base + (float)node[0] * TERRAIN_HEIGHT_STEP;
    r_max = base + (float)node[1] * TERRAIN_HEIGHT_STEP;
}

}
