#include <editor/assets/import/terrain_cooker.h>
#include <core/assets/asset_common.h>
#include <core/assets/terrain.h>
#include <core/threading/jobs.h>
#include <core/io/file_io.h>
#include <core/project/project.h>
#include <editor/application/editor_context.h>
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace hh {

static constexpr size_t WINDOW_ROW = TerrainCooker::WINDOW_SAMPLES;

static size_t _window_index(int64_t p_x, int64_t p_z)
{
    return (size_t)(p_z + TerrainCooker::WINDOW_APRON) * WINDOW_ROW + (size_t)(p_x + TerrainCooker::WINDOW_APRON);
}

static uint32_t _morton(uint32_t p_x, uint32_t p_y)
{
    uint32_t m = 0;
    for (uint32_t b = 0; b < 16; b++) m |= ((p_x >> b) & 1u) << (2 * b) | ((p_y >> b) & 1u) << (2 * b + 1);
    return m;
}

static uint64_t _align(uint64_t p_value, uint64_t p_align)
{
    return (p_value + p_align - 1) / p_align * p_align;
}

static void _tile_bounds(const std::vector<uint16_t>& p_window, uint16_t* r_bounds)
{
    uint32_t level_base[TERRAIN_LOD_COUNT];
    uint32_t base = 0;
    for (uint32_t l = 0; l < TERRAIN_LOD_COUNT; l++) {
        level_base[l] = base;
        base += (1u << l) * (1u << l);
    }

    const uint32_t leaf = TERRAIN_LOD_COUNT - 1;
    const uint32_t leaf_n = 1u << leaf;
    const int64_t leaf_q = TERRAIN_TILE_QUADS >> leaf;
    for (uint32_t j = 0; j < leaf_n; j++) {
        for (uint32_t i = 0; i < leaf_n; i++) {
            uint16_t lo = UINT16_MAX;
            uint16_t hi = 0;
            for (int64_t y = 0; y <= leaf_q; y++) {
                for (int64_t x = 0; x <= leaf_q; x++) {
                    const uint16_t h = p_window[_window_index((int64_t)i * leaf_q + x, (int64_t)j * leaf_q + y)];
                    lo = std::min(lo, h);
                    hi = std::max(hi, h);
                }
            }
            uint16_t* node = r_bounds + 2 * (level_base[leaf] + j * leaf_n + i);
            node[0] = lo;
            node[1] = hi;
        }
    }

    for (uint32_t l = leaf; l-- > 0;) {
        const uint32_t n = 1u << l;
        const uint32_t cn = n * 2;
        for (uint32_t j = 0; j < n; j++) {
            for (uint32_t i = 0; i < n; i++) {
                uint16_t lo = UINT16_MAX;
                uint16_t hi = 0;
                for (uint32_t c = 0; c < 4; c++) {
                    const uint16_t* child = r_bounds + 2 * (level_base[l + 1] + (j * 2 + (c >> 1)) * cn + i * 2 + (c & 1));
                    lo = std::min(lo, child[0]);
                    hi = std::max(hi, child[1]);
                }
                uint16_t* node = r_bounds + 2 * (level_base[l] + j * n + i);
                node[0] = lo;
                node[1] = hi;
            }
        }
    }
}

void TerrainCooker::evaluate(const TerrainBase& p_base, const TerrainSettings& p_settings, int32_t p_tile_x, int32_t p_tile_z, std::vector<int32_t>& r_heights)
{
    const int32_t ground = terrain_height_steps(p_settings.ground_height);
    const float scale = (p_settings.height_max - p_settings.height_min) / 65535.0f;
    const int64_t left = -(int64_t)((p_base.width - 1) / 2);
    const int64_t top = -(int64_t)((p_base.height - 1) / 2);
    const int64_t x0 = (int64_t)p_tile_x * TERRAIN_TILE_QUADS - WINDOW_APRON - left;
    const int64_t z0 = (int64_t)p_tile_z * TERRAIN_TILE_QUADS - WINDOW_APRON - top;
    r_heights.assign(WINDOW_ROW * WINDOW_ROW, ground);
    for (int64_t j = 0; j < (int64_t)WINDOW_ROW; j++) {
        const int64_t z = z0 + j;
        if (z < 0 || z >= (int64_t)p_base.height) continue;
        for (int64_t i = 0; i < (int64_t)WINDOW_ROW; i++) {
            const int64_t x = x0 + i;
            if (x < 0 || x >= (int64_t)p_base.width) continue;
            r_heights[(size_t)j * WINDOW_ROW + (size_t)i] = terrain_height_steps(p_settings.height_min + (float)p_base.samples[(size_t)z * p_base.width + (size_t)x] * scale);
        }
    }
}

static bool _touched(const std::vector<int32_t>& p_heights, int32_t p_ground)
{
    for (int64_t z = 0; z <= (int64_t)TERRAIN_TILE_QUADS; z++) {
        for (int64_t x = 0; x <= (int64_t)TERRAIN_TILE_QUADS; x++) {
            if (p_heights[_window_index(x, z)] != p_ground) return true;
        }
    }
    return false;
}

Error TerrainCooker::write_cooked(const std::filesystem::path& p_bin, Guid p_guid, const TerrainBase& p_base, const TerrainSettings& p_settings, const ImportStep& p_step)
{
    using enum Error;
    struct CellRef {
        int32_t x;
        int32_t z;
    };
    const auto cell_of = [](int64_t p_sample) { return (int32_t)std::floor((double)p_sample / (double)TERRAIN_TILE_QUADS); };
    const int64_t left = -(int64_t)((p_base.width - 1) / 2);
    const int64_t top = -(int64_t)((p_base.height - 1) / 2);
    const int32_t cx0 = cell_of(left - 1), cx1 = cell_of(left + p_base.width);
    const int32_t cz0 = cell_of(top - 1), cz1 = cell_of(top + p_base.height);
    if (!terrain_cell_valid(cx0, cz0) || !terrain_cell_valid(cx1, cz1)) {
        log_write("Terrain: the heightmap is bigger than the world (%d m a side).", TERRAIN_GRID_TILES * (int32_t)TERRAIN_TILE_QUADS);
        return FAILED;
    }
    std::vector<CellRef> order;
    for (int32_t z = cz0; z <= cz1; z++) {
        for (int32_t x = cx0; x <= cx1; x++) order.push_back({ x, z });
    }
    std::sort(order.begin(), order.end(), [](const CellRef& a, const CellRef& b) { return _morton((uint32_t)(a.x + TERRAIN_GRID_HALF), (uint32_t)(a.z + TERRAIN_GRID_HALF)) < _morton((uint32_t)(b.x + TERRAIN_GRID_HALF), (uint32_t)(b.z + TERRAIN_GRID_HALF)); });

    uint64_t lod_samples = 0;
    for (uint32_t l = 0; l < TERRAIN_LOD_COUNT; l++) lod_samples += (uint64_t)terrain_lod_samples(l) * terrain_lod_samples(l);
    const uint32_t height_size = (uint32_t)(lod_samples * sizeof(uint16_t));
    const uint64_t tile_stride = _align(height_size, TERRAIN_PAGE_ALIGN);
    const uint32_t bounds_nodes = terrain_bounds_nodes();
    const int32_t ground = terrain_height_steps(p_settings.ground_height);

    std::vector<TerrainTileEntry> directory;
    std::vector<uint16_t> bounds;
    std::vector<uint16_t> coarse;
    std::vector<uint8_t> blocks;
    std::vector<int32_t> heights;
    std::vector<uint16_t> window(WINDOW_ROW * WINDOW_ROW);
    bool clipped = false;
    for (size_t n = 0; n < order.size(); n++) {
        p_step.report((float)n / (float)order.size());
        if (p_step.cancelled()) return CANCELED;
        evaluate(p_base, p_settings, order[n].x, order[n].z, heights);
        if (!_touched(heights, ground)) continue;
        if (directory.size() >= TERRAIN_MAX_TILES) {
            log_write("Terrain: more than %u tiles.", TERRAIN_MAX_TILES);
            return FAILED;
        }
        const int32_t base = *std::min_element(heights.begin(), heights.end());
        for (size_t i = 0; i < heights.size(); i++) {
            const int32_t relative = heights[i] - base;
            clipped = clipped || relative > UINT16_MAX;
            window[i] = (uint16_t)std::min(relative, (int32_t)UINT16_MAX);
        }

        const uint64_t offset = blocks.size();
        directory.push_back({ offset, order[n].x, order[n].z, base, height_size });
        blocks.resize((size_t)(offset + tile_stride), 0);
        uint16_t* out = reinterpret_cast<uint16_t*>(blocks.data() + offset);
        for (uint32_t l = 0; l < TERRAIN_LOD_COUNT; l++) {
            const int64_t stride = (int64_t)1 << l;
            const uint32_t s = terrain_lod_samples(l);
            const uint16_t* lod = out;
            for (uint32_t j = 0; j < s; j++) {
                for (uint32_t i = 0; i < s; i++) *out++ = window[_window_index(((int64_t)i - (int64_t)TERRAIN_APRON) * stride, ((int64_t)j - (int64_t)TERRAIN_APRON) * stride)];
            }
            if (l != TERRAIN_COARSE_LOD) continue;
            coarse.insert(coarse.end(), lod, lod + (size_t)s * s);
            coarse.resize(directory.size() * terrain_coarse_samples(), 0);
        }
        bounds.resize(directory.size() * bounds_nodes * 2);
        _tile_bounds(window, bounds.data() + (directory.size() - 1) * bounds_nodes * 2);
    }
    if (clipped) log_write("Terrain: some 256 m tiles rise more than 512 m, their peaks were cut off.");

    TerrainPayloadHeader ph{};
    ph.format_version = TERRAIN_FORMAT_VERSION;
    ph.tile_quads = TERRAIN_TILE_QUADS;
    ph.apron = TERRAIN_APRON;
    ph.lod_count = TERRAIN_LOD_COUNT;
    ph.tile_count = (uint32_t)directory.size();
    ph.coarse_lod = TERRAIN_COARSE_LOD;
    ph.bounds_nodes = bounds_nodes;
    ph.height_step = TERRAIN_HEIGHT_STEP;
    ph.bounds_offset = sizeof(AssetHeader) + sizeof(TerrainPayloadHeader);
    ph.bounds_size = bounds.size() * sizeof(uint16_t);
    ph.coarse_offset = ph.bounds_offset + ph.bounds_size;
    ph.coarse_size = coarse.size() * sizeof(uint16_t);
    ph.directory_offset = ph.coarse_offset + ph.coarse_size;
    ph.directory_size = directory.size() * sizeof(TerrainTileEntry);
    const uint64_t tiles_offset = _align(ph.directory_offset + ph.directory_size, TERRAIN_PAGE_ALIGN);
    const uint64_t total = tiles_offset + blocks.size();
    for (TerrainTileEntry& tile : directory) tile.offset += tiles_offset;

    std::vector<uint8_t> bin((size_t)total, 0);
    AssetHeader ah{};
    ah.magic = BCON_MAGIC;
    ah.version = ASSET_VERSION;
    ah.guid = p_guid;
    ah.type = AssetType::TERRAIN;
    ah.payload_size = (uint32_t)(total - sizeof(AssetHeader));
    const auto put = [&](uint64_t p_offset, const void* p_data, size_t p_size) {
        if (p_size) std::memcpy(bin.data() + p_offset, p_data, p_size);
    };
    put(0, &ah, sizeof(ah));
    put(sizeof(ah), &ph, sizeof(ph));
    put(ph.bounds_offset, bounds.data(), (size_t)ph.bounds_size);
    put(ph.coarse_offset, coarse.data(), (size_t)ph.coarse_size);
    put(ph.directory_offset, directory.data(), (size_t)ph.directory_size);
    put(tiles_offset, blocks.data(), blocks.size());
    std::error_code ec;
    std::filesystem::create_directories(p_bin.parent_path(), ec);
    return write_file_atomic(p_bin, bin.data(), bin.size()) ? OK : FAILED;
}

Error TerrainCooker::_load_image(const std::filesystem::path& p_image, TerrainBase& r_base)
{
    using enum Error;
    FILE* file = open_file(p_image, "rb");
    if (!file) return FAILED;
    const bool sixteen = stbi_is_16_bit_from_file(file) != 0;
    int w = 0, h = 0, channels = 0;
    stbi_us* pixels = stbi_load_from_file_16(file, &w, &h, &channels, 1);
    std::fclose(file);
    if (!pixels) return FAILED;
    if (w < 2 || h < 2) {
        stbi_image_free(pixels);
        return FAILED;
    }
    if (!sixteen) log_write("Terrain import: '%s' is 8-bit. Heights will show visible steps; export 16-bit for smooth terrain.", p_image.string().c_str());
    r_base.width = (uint32_t)w;
    r_base.height = (uint32_t)h;
    r_base.bits = sixteen ? 16u : 8u;
    r_base.samples.assign(pixels, pixels + (size_t)w * h);
    stbi_image_free(pixels);
    return OK;
}

Error TerrainCooker::_cook(const Job& p_job)
{
    using enum Error;
    const ImportStep& step = p_job.step;

    TerrainBase base;
    if (!p_job.image.empty()) {
        if (_load_image(p_job.image, base) != OK) return FAILED;
        if (base.save(p_job.staged_base, p_job.scene) != OK) return FAILED;
    } else if (base.load(p_job.base) != OK) {
        log_write("Terrain: couldn't read the base heightmap '%s'.", p_job.base.string().c_str());
        return FAILED;
    }
    step.report(LOAD_SHARE);
    if (step.cancelled()) return CANCELED;

    const ImportStep tile_step = step.sub(LOAD_SHARE, TILES_END);
    const Error err = write_cooked(p_job.staged_bin, p_job.scene, base, p_job.settings, tile_step);
    if (err != OK) return err;
    step.report(1.0f);
    return OK;
}

bool TerrainCooker::_start(EditorContext& ctx, Guid p_scene, const std::filesystem::path& p_scene_path, const std::filesystem::path& p_image, const TerrainSettings& p_settings)
{
    if (!ctx.project || !ctx.imports || !p_scene.valid()) return false;
    if (p_settings.height_max <= p_settings.height_min) {
        log_write("Terrain: the white height must be above the black height.");
        return false;
    }
    const Project& project = *ctx.project;
    Job job;
    job.image = p_image;
    job.scene = p_scene;
    job.settings = p_settings;
    job.base = project.source_path(p_scene);
    std::shared_ptr<ImportSession> session = ctx.imports->begin(project, p_scene_path);
    if (!session) return false;
    job.staged_bin = session->stage_content(project.content_path(p_scene), p_scene, true);
    if (!p_image.empty()) job.staged_base = session->stage_content(job.base, p_scene, false);
    job.step = session->step();
    job_system().run_background_owned([job, session]{
        session->finish(TerrainCooker::_cook(job));
    }, nullptr, "Terrain Generate");
    return true;
}

bool TerrainCooker::import_heightmap(EditorContext& ctx, Guid p_scene, const std::filesystem::path& p_scene_path, const std::filesystem::path& p_image, const TerrainSettings& p_settings)
{
    return !p_image.empty() && _start(ctx, p_scene, p_scene_path, p_image, p_settings);
}

bool TerrainCooker::generate(EditorContext& ctx, Guid p_scene, const std::filesystem::path& p_scene_path, const TerrainSettings& p_settings)
{
    return _start(ctx, p_scene, p_scene_path, {}, p_settings);
}

}
