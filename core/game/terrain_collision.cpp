#include <core/game/terrain_collision.h>
#include <core/threading/jobs.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <fstream>
#include <thread>

namespace hh {

static constexpr uint32_t CORE_SAMPLES = TERRAIN_TILE_QUADS + 1;
static constexpr uint32_t FLAT_SAMPLES = 9;
static constexpr float TILE_METERS = (float)TERRAIN_TILE_QUADS;

struct CellBuildInfo
{
    std::filesystem::path path;
    uint64_t offset = 0;
    vec3 origin = vec3(0.0f);
    float base = 0.0f;
    bool flat = true;
};

static void _build_cell(const CellBuildInfo& p_info, PhysicsHeightField& r_field)
{
    if (p_info.flat) {
        const std::vector<float> heights((size_t)FLAT_SAMPLES * FLAT_SAMPLES, p_info.base);
        const float step = TILE_METERS / (float)(FLAT_SAMPLES - 1);
        r_field = PhysicsWorld::build_height_field(heights.data(), FLAT_SAMPLES, p_info.origin, vec3(step, 1.0f, step));
        return;
    }
    const uint32_t row = terrain_lod_samples(0);
    std::vector<uint16_t> raw((size_t)row * row);
    std::ifstream in(p_info.path, std::ios::binary);
    if (!in) return;
    in.seekg((std::streamoff)p_info.offset);
    in.read(reinterpret_cast<char*>(raw.data()), (std::streamsize)(raw.size() * sizeof(uint16_t)));
    if (!in) return;

    std::vector<float> heights((size_t)CORE_SAMPLES * CORE_SAMPLES);
    for (uint32_t y = 0; y < CORE_SAMPLES; y++) {
        for (uint32_t x = 0; x < CORE_SAMPLES; x++) heights[(size_t)y * CORE_SAMPLES + x] = p_info.base + (float)raw[(size_t)(y + TERRAIN_APRON) * row + x + TERRAIN_APRON] * TERRAIN_HEIGHT_STEP;
    }
    r_field = PhysicsWorld::build_height_field(heights.data(), CORE_SAMPLES, p_info.origin, vec3(1.0f));
}

void TerrainCollision::clear(PhysicsWorld& r_physics)
{
    for (const std::shared_ptr<Build>& b : inflight) {
        while (!b->done.load(std::memory_order_acquire)) std::this_thread::yield();
        PhysicsWorld::release_height_field(b->field);
    }
    inflight.clear();
    for (auto& [key, cell] : cells) {
        if (cell.body.valid()) r_physics.destroy_body(cell.body);
    }
    cells.clear();
    source.close();
    guid = {};
    path.clear();
    lowest = 0.0f;
    active = false;
}

void TerrainCollision::_open()
{
    active = guid.valid() && settings.enabled;
    if (!active) return;
    std::error_code ec;
    if (path.empty() || !std::filesystem::exists(path, ec) || source.open(guid, path) != Error::OK) source.close();
    ground = (float)terrain_height_steps(settings.ground_height) * TERRAIN_HEIGHT_STEP;
    lowest = ground;
    for (uint32_t t = 0; t < source.tile_count(); t++) {
        float lo, hi;
        source.node_range(t, 0, 0, 0, lo, hi);
        lowest = std::min(lowest, lo);
    }
}

void TerrainCollision::update(PhysicsWorld& r_physics, Guid p_terrain, const std::filesystem::path& p_path, const TerrainSettings& p_settings, const std::vector<vec3>& p_anchors)
{
    if (p_terrain != guid || p_path != path || p_settings != settings) {
        clear(r_physics);
        guid = p_terrain;
        path = p_path;
        settings = p_settings;
        _open();
    }
    if (active) _stream(r_physics, p_anchors);
}

static float _cell_distance(int32_t p_x, int32_t p_z, const std::vector<vec3>& p_anchors)
{
    const vec2 lo = vec2((float)p_x, (float)p_z) * TILE_METERS;
    const vec2 hi = lo + vec2(TILE_METERS);
    float best = FLT_MAX;
    for (const vec3& a : p_anchors) best = std::min(best, length(glm::max(glm::max(lo - vec2(a.x, a.z), vec2(0.0f)), vec2(a.x, a.z) - hi)));
    return best;
}

void TerrainCollision::_stream(PhysicsWorld& r_physics, const std::vector<vec3>& p_anchors)
{
    for (size_t i = 0; i < inflight.size();) {
        Build& b = *inflight[i];
        if (!b.done.load(std::memory_order_acquire)) {
            i++;
            continue;
        }
        Cell& cell = cells[b.cell];
        cell.loading = false;
        if (cell.distance < UNLOAD_RADIUS && !cell.body.valid()) cell.body = r_physics.create_height_field_body(b.field, FRICTION);
        else PhysicsWorld::release_height_field(b.field);
        inflight[i] = inflight.back();
        inflight.pop_back();
    }

    for (const vec3& a : p_anchors) {
        const int32_t x0 = (int32_t)std::floor((a.x - LOAD_RADIUS) / TILE_METERS);
        const int32_t x1 = (int32_t)std::floor((a.x + LOAD_RADIUS) / TILE_METERS);
        const int32_t z0 = (int32_t)std::floor((a.z - LOAD_RADIUS) / TILE_METERS);
        const int32_t z1 = (int32_t)std::floor((a.z + LOAD_RADIUS) / TILE_METERS);
        for (int32_t z = z0; z <= z1; z++) {
            for (int32_t x = x0; x <= x1; x++) {
                Cell& cell = cells[_key(x, z)];
                cell.x = x;
                cell.z = z;
            }
        }
    }

    _order.clear();
    for (auto it = cells.begin(); it != cells.end();) {
        Cell& cell = it->second;
        cell.distance = _cell_distance(cell.x, cell.z, p_anchors);
        if (cell.distance > UNLOAD_RADIUS && !cell.loading) {
            if (cell.body.valid()) r_physics.destroy_body(cell.body);
            it = cells.erase(it);
            continue;
        }
        if (!cell.body.valid() && !cell.loading && cell.distance < LOAD_RADIUS) _order.push_back(it->first);
        ++it;
    }
    std::sort(_order.begin(), _order.end(), [&](uint64_t a, uint64_t b) { return cells[a].distance < cells[b].distance; });

    for (const uint64_t key : _order) {
        Cell& cell = cells[key];
        CellBuildInfo info;
        info.origin = vec3((float)cell.x, 0.0f, (float)cell.z) * TILE_METERS;
        info.base = ground;
        const uint32_t tile = source.tile_at(cell.x, cell.z);
        if (tile != TerrainSource::NO_TILE) {
            info.flat = false;
            info.path = source.path;
            info.offset = source.tiles[tile].offset + source.lod_offsets[0];
            info.base = source.tile_base(tile);
        }
        if (cell.distance <= 0.0f) {
            PhysicsHeightField field;
            _build_cell(info, field);
            cell.body = r_physics.create_height_field_body(field, FRICTION);
            continue;
        }
        if (inflight.size() >= MAX_INFLIGHT) continue;
        std::shared_ptr<Build> b = std::make_shared<Build>();
        b->cell = key;
        cell.loading = true;
        inflight.push_back(b);
        job_system().run_background_owned([b, info] {
            _build_cell(info, b->field);
            b->done.store(true, std::memory_order_release);
        }, nullptr, "Terrain Collision");
    }
}

}
