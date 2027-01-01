#pragma once
#include <core/assets/terrain.h>
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace hh {

struct TerrainSource
{
    static constexpr uint32_t NO_TILE = 0xFFFFFFFFu;

    Guid guid;
    std::filesystem::path path;
    TerrainPayloadHeader header{};
    std::vector<uint16_t> bounds;
    std::vector<uint16_t> coarse;
    std::vector<TerrainTileEntry> tiles;
    std::unordered_map<uint32_t, uint32_t> cells;
    uint64_t lod_offsets[TERRAIN_LOD_COUNT] = {};
    uint32_t bounds_level_base[TERRAIN_LOD_COUNT] = {};

    Error open(Guid p_guid, const std::filesystem::path& p_path);
    void close();
    bool valid() const { return guid.valid(); }

    uint32_t tile_count() const { return (uint32_t)tiles.size(); }
    uint32_t tile_at(int32_t p_x, int32_t p_z) const;
    float tile_base(uint32_t p_tile) const { return (float)tiles[p_tile].base * TERRAIN_HEIGHT_STEP; }
    void node_range(uint32_t p_tile, uint32_t p_level, uint32_t p_i, uint32_t p_j, float& r_min, float& r_max) const;
};

}
