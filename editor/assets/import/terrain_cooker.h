#pragma once
#include <editor/assets/import/asset_import_tracker.h>
#include <core/assets/terrain.h>
#include <core/scene/scene_settings.h>
#include <filesystem>
#include <vector>

namespace hh {

struct EditorContext;

struct TerrainCooker
{
    static constexpr float LOAD_SHARE = 0.1f;
    static constexpr float TILES_END = 0.95f;
    static constexpr uint32_t WINDOW_APRON = TERRAIN_APRON << (TERRAIN_LOD_COUNT - 1);
    static constexpr uint32_t WINDOW_SAMPLES = TERRAIN_TILE_QUADS + 1 + 2 * WINDOW_APRON;

    struct Job {
        std::filesystem::path image;
        std::filesystem::path base;
        std::filesystem::path staged_base;
        std::filesystem::path staged_bin;
        Guid scene;
        TerrainSettings settings;
        ImportStep step;
    };

    static void evaluate(const TerrainBase& p_base, const TerrainSettings& p_settings, int32_t p_tile_x, int32_t p_tile_z, std::vector<int32_t>& r_heights);
    static Error write_cooked(const std::filesystem::path& p_bin, Guid p_guid, const TerrainBase& p_base, const TerrainSettings& p_settings, const ImportStep& p_step);
    static bool import_heightmap(EditorContext& ctx, Guid p_scene, const std::filesystem::path& p_scene_path, const std::filesystem::path& p_image, const TerrainSettings& p_settings);
    static bool generate(EditorContext& ctx, Guid p_scene, const std::filesystem::path& p_scene_path, const TerrainSettings& p_settings);

    static Error _load_image(const std::filesystem::path& p_image, TerrainBase& r_base);
    static Error _cook(const Job& p_job);
    static bool _start(EditorContext& ctx, Guid p_scene, const std::filesystem::path& p_scene_path, const std::filesystem::path& p_image, const TerrainSettings& p_settings);
};

}
