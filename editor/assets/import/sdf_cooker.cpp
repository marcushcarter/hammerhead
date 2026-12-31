#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/import/sdf_cooker.h>
#include <editor/assets/import/mesh_cooker_internal.h>
#include <core/assets/mesh.h>
#include <meshoptimizer.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <vector>
#include <editor/assets/import/asset_import_tracker.h>
#include <atomic>
#include <chrono>
#include <thread>

namespace hh {

struct SdfTri
{
    vec3 a, b, c, n;
    ivec3 lo, hi;
    uint32_t slot;
};

struct SdfVertexKey
{
    vec3 position;
    uint32_t slot;
};

struct SdfMesh
{
    std::vector<SdfVertexKey> welded;
    std::vector<vec3> positions;
    std::vector<uint32_t> indices;
};

struct SdfGrid
{
    vec3 origin = vec3(0.0f);
    float voxel = 0.0f;
    uvec3 dims = uvec3(2u);
    std::vector<float> dist2;
    std::vector<vec3> closest;
    std::vector<uint16_t> slots;
    std::vector<uint32_t> tri_of;
    std::vector<int8_t> face_sign;
    std::vector<float> dist;
    std::vector<uint8_t> state;

    size_t row() const { return dims.x; }
    size_t slice() const { return (size_t)dims.x * dims.y; }
    size_t total() const { return slice() * dims.z; }
    vec3 position(size_t p_x, size_t p_y, size_t p_z) const { return origin + vec3((float)p_x, (float)p_y, (float)p_z) * voxel; }
};

static constexpr uint8_t UNKNOWN = 0, BLOCKER = 1, OUTSIDE = 2;

static constexpr float SHARE_SIMPLIFY = 0.1f;
static constexpr float SHARE_RASTER = 0.75f;
static constexpr float SHARE_SWEEP = 0.95f;

static vec3 _closest(const vec3& p, const vec3& a, const vec3& b, const vec3& c)
{
    const vec3 ab = b - a;
    const vec3 ac = c - a;
    const vec3 ap = p - a;
    const float d1 = dot(ab, ap);
    const float d2 = dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const vec3 bp = p - b;
    const float d3 = dot(ab, bp);
    const float d4 = dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
    const vec3 cp = p - c;
    const float d5 = dot(ab, cp);
    const float d6 = dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float denom = 1.0f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

static void _report(const ImportStep* p_step, float p_t)
{
    if (p_step) p_step->report(p_t);
}

static bool _cancelled(const ImportStep* p_step)
{
    return p_step && p_step->cancelled();
}

float SdfCooker::voxel_size(vec3 p_extent)
{
    return std::clamp(std::max(p_extent.x, std::max(p_extent.y, p_extent.z)) / VOXELS_PER_AXIS, VOXEL_MIN, VOXEL_MAX);
}

static void _weld(const std::vector<vec3>& p_positions, const std::vector<uint32_t>& p_vertex_slots, const std::vector<uint32_t>& p_indices, size_t p_index_count, SdfMesh& r_mesh)
{
    std::vector<SdfVertexKey> keys(p_positions.size());
    for (size_t v = 0; v < p_positions.size(); v++) keys[v] = { p_positions[v], v < p_vertex_slots.size() ? std::min<uint32_t>(p_vertex_slots[v], MESH_SDF_DISTANCE_MASK) : 0u };
    std::vector<uint32_t> remap(p_positions.size());
    const size_t unique = meshopt_generateVertexRemap(remap.data(), p_indices.data(), p_index_count, keys.data(), keys.size(), sizeof(SdfVertexKey));
    r_mesh.welded.resize(unique);
    meshopt_remapVertexBuffer(r_mesh.welded.data(), keys.data(), keys.size(), sizeof(SdfVertexKey), remap.data());
    r_mesh.positions.resize(unique);
    for (size_t v = 0; v < unique; v++) r_mesh.positions[v] = r_mesh.welded[v].position;
    r_mesh.indices.resize(p_index_count);
    meshopt_remapIndexBuffer(r_mesh.indices.data(), p_indices.data(), p_index_count, remap.data());
}

static void _grid_fit(const SdfMesh& p_mesh, SdfGrid& r_grid)
{
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (uint32_t i : p_mesh.indices) {
        lo = glm::min(lo, p_mesh.positions[i]);
        hi = glm::max(hi, p_mesh.positions[i]);
    }
    const vec3 extent = glm::max(hi - lo, vec3(0.0f));

    float voxel = SdfCooker::voxel_size(extent);
    uvec3 dims(2u);
    for (uint32_t guard = 0; guard < 512; guard++) {
        const vec3 span = extent + vec3(2.0f * SdfCooker::PAD_VOXELS * voxel);
        dims = uvec3(glm::max(glm::ceil(span / voxel), vec3(1.0f))) + 1u;
        const uint64_t total = (uint64_t)dims.x * dims.y * dims.z;
        const uint32_t widest = std::max(dims.x, std::max(dims.y, dims.z));
        if (total <= SdfCooker::MAX_SAMPLES && widest <= SdfCooker::MAX_AXIS) break;
        const float ratio = std::max(std::cbrt((float)total / (float)SdfCooker::MAX_SAMPLES), (float)widest / (float)SdfCooker::MAX_AXIS);
        voxel *= std::max(SdfCooker::VOXEL_GROWTH, ratio);
    }
    r_grid.voxel = voxel;
    r_grid.dims = dims;
    r_grid.origin = (lo + hi) * 0.5f - vec3(dims - 1u) * voxel * 0.5f;
}

static std::vector<uint32_t> _simplify(const SdfMesh& p_mesh, float p_voxel)
{
    std::vector<uint32_t> source(p_mesh.indices.size());
    size_t n = meshopt_simplify(source.data(), p_mesh.indices.data(), p_mesh.indices.size(), &p_mesh.positions[0].x, p_mesh.positions.size(), sizeof(vec3), 0, p_voxel * SdfCooker::SOURCE_ERROR_VOXELS, meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune, nullptr);
    if (n / 3 > SdfCooker::SOURCE_MAX_TRIS) n = meshopt_simplifySloppy(source.data(), p_mesh.indices.data(), p_mesh.indices.size(), &p_mesh.positions[0].x, p_mesh.positions.size(), sizeof(vec3), nullptr, (size_t)SdfCooker::SOURCE_MAX_TRIS * 3, FLT_MAX, nullptr);
    if (n < 3) {
        if (p_mesh.indices.size() / 3 > SdfCooker::SOURCE_MAX_TRIS) return {};
        source = p_mesh.indices;
        n = p_mesh.indices.size();
    }
    source.resize(n);
    return source;
}

static std::vector<SdfTri> _triangles(const SdfMesh& p_mesh, const std::vector<uint32_t>& p_source, const SdfGrid& p_grid)
{
    const vec3 origin = p_grid.origin;
    const float voxel = p_grid.voxel;
    const uvec3 dims = p_grid.dims;

    const float seed = SdfCooker::SEED_VOXELS * voxel;
    const ivec3 last = ivec3(dims) - 1;
    std::vector<SdfTri> tris;
    const size_t n = p_source.size();
    tris.reserve(n / 3);
    for (size_t t = 0; t + 2 < n; t += 3) {
        SdfTri tri{};
        tri.a = p_mesh.positions[p_source[t]];
        tri.b = p_mesh.positions[p_source[t + 1]];
        tri.c = p_mesh.positions[p_source[t + 2]];
        tri.n = cross(tri.b - tri.a, tri.c - tri.a);
        if (dot(tri.n, tri.n) < 1e-24f) continue;
        const vec3 tmin = glm::min(tri.a, glm::min(tri.b, tri.c));
        const vec3 tmax = glm::max(tri.a, glm::max(tri.b, tri.c));
        tri.lo = glm::clamp(ivec3(glm::floor((tmin - origin - seed) / voxel)), ivec3(0), last);
        tri.hi = glm::clamp(ivec3(glm::ceil((tmax - origin + seed) / voxel)), ivec3(0), last);
        tri.slot = p_mesh.welded[p_source[t]].slot;
        tris.push_back(tri);
    }
    return tris;
}

static bool _raster(const std::vector<SdfTri>& p_tris, const ImportStep* p_step, SdfGrid& r_grid)
{
    const float voxel = r_grid.voxel;
    const uvec3 dims = r_grid.dims;
    const size_t sx = r_grid.row();
    const size_t sxy = r_grid.slice();
    std::vector<float>& dist2 = r_grid.dist2;
    std::vector<vec3>& closest = r_grid.closest;
    std::vector<uint16_t>& slots = r_grid.slots;
    std::vector<uint32_t>& tri_of = r_grid.tri_of;
    std::vector<int8_t>& face_sign = r_grid.face_sign;

    const float seed = SdfCooker::SEED_VOXELS * voxel;
    const uint32_t thread_count = std::clamp<uint32_t>(std::thread::hardware_concurrency(), 1u, std::min<uint32_t>(SdfCooker::MAX_THREADS, dims.z));
    std::atomic<uint64_t> done{ 0 };
    std::atomic<bool> abort{ false };
    const float seed2 = seed * seed;
    auto raster = [&](int32_t p_z0, int32_t p_z1) {
        uint32_t pending = 0;
        for (uint32_t ti = 0; ti < (uint32_t)p_tris.size(); ti++) {
            const SdfTri& tri = p_tris[ti];
            if (++pending == SdfCooker::PROGRESS_TRIS) {
                done.fetch_add(pending, std::memory_order_relaxed);
                pending = 0;
                if (abort.load(std::memory_order_relaxed)) return;
            }
            const int32_t z_lo = std::max(tri.lo.z, p_z0);
            const int32_t z_hi = std::min(tri.hi.z, p_z1 - 1);
            for (int32_t z = z_lo; z <= z_hi; z++) {
                for (int32_t y = tri.lo.y; y <= tri.hi.y; y++) {
                    for (int32_t x = tri.lo.x; x <= tri.hi.x; x++) {
                        const vec3 p = r_grid.position(x, y, z);
                        const vec3 q = _closest(p, tri.a, tri.b, tri.c);
                        const vec3 pq = p - q;
                        const float d2 = dot(pq, pq);
                        const size_t i = (size_t)x + (size_t)y * sx + (size_t)z * sxy;
                        if (d2 < dist2[i] && d2 <= seed2) {
                            dist2[i] = d2;
                            closest[i] = q;
                            slots[i] = (uint16_t)tri.slot;
                            tri_of[i] = ti;
                            face_sign[i] = dot(pq, tri.n) >= 0.0f ? 1 : -1;
                        }
                    }
                }
            }
        }
        done.fetch_add(pending, std::memory_order_relaxed);
    };
    {
        std::vector<std::thread> workers;
        const int32_t slab = (int32_t)((dims.z + thread_count - 1) / thread_count);
        for (uint32_t w = 0; w < thread_count; w++) {
            const int32_t z0 = (int32_t)w * slab;
            const int32_t z1 = std::min<int32_t>(z0 + slab, (int32_t)dims.z);
            if (z0 < z1) workers.emplace_back(raster, z0, z1);
        }
        const uint64_t work = (uint64_t)p_tris.size() * workers.size();
        while (done.load(std::memory_order_relaxed) < work) {
            if (_cancelled(p_step)) {
                abort.store(true);
                break;
            }
            _report(p_step, SHARE_SIMPLIFY + (SHARE_RASTER - SHARE_SIMPLIFY) * (float)done.load(std::memory_order_relaxed) / (float)std::max<uint64_t>(work, 1));
            std::this_thread::sleep_for(std::chrono::milliseconds(SdfCooker::PROGRESS_POLL_MS));
        }
        for (std::thread& t : workers) t.join();
        if (abort.load()) return false;
    }
    return true;
}

static bool _sweep(const ImportStep* p_step, SdfGrid& r_grid)
{
    const uvec3 dims = r_grid.dims;
    const size_t sx = r_grid.row();
    const size_t sxy = r_grid.slice();
    std::vector<float>& dist2 = r_grid.dist2;
    std::vector<vec3>& closest = r_grid.closest;
    std::vector<uint16_t>& slots = r_grid.slots;
    std::vector<uint32_t>& tri_of = r_grid.tri_of;

    static const ivec3 BEHIND[13] = {
        { -1, -1, -1 }, { 0, -1, -1 }, { 1, -1, -1 },
        { -1, 0, -1 }, { 0, 0, -1 }, { 1, 0, -1 },
        { -1, 1, -1 }, { 0, 1, -1 }, { 1, 1, -1 },
        { -1, -1, 0 }, { 0, -1, 0 }, { 1, -1, 0 },
        { -1, 0, 0 },
    };
    const ivec3 idims = ivec3(dims);
    auto relax = [&](int32_t x, int32_t y, int32_t z, int32_t p_dir) {
        const size_t i = (size_t)x + (size_t)y * sx + (size_t)z * sxy;
        const vec3 p = r_grid.position(x, y, z);
        for (const ivec3& o : BEHIND) {
            const ivec3 j = ivec3(x, y, z) + o * p_dir;
            if (any(lessThan(j, ivec3(0))) || any(greaterThanEqual(j, idims))) continue;
            const size_t k = (size_t)j.x + (size_t)j.y * sx + (size_t)j.z * sxy;
            if (dist2[k] == FLT_MAX) continue;
            const vec3 pq = p - closest[k];
            const float d2 = dot(pq, pq);
            if (d2 < dist2[i]) {
                dist2[i] = d2;
                closest[i] = closest[k];
                slots[i] = slots[k];
                tri_of[i] = tri_of[k];
            }
        }
    };
    const uint32_t sweeps = SdfCooker::SWEEP_ROUNDS * 2;
    for (uint32_t s = 0; s < sweeps; s++) {
        if (_cancelled(p_step)) return false;
        if ((s & 1u) == 0) {
            for (int32_t z = 0; z < idims.z; z++)
                for (int32_t y = 0; y < idims.y; y++)
                    for (int32_t x = 0; x < idims.x; x++) relax(x, y, z, 1);
        } else {
            for (int32_t z = idims.z - 1; z >= 0; z--)
                for (int32_t y = idims.y - 1; y >= 0; y--)
                    for (int32_t x = idims.x - 1; x >= 0; x--) relax(x, y, z, -1);
        }
        _report(p_step, SHARE_RASTER + (SHARE_SWEEP - SHARE_RASTER) * (float)(s + 1) / (float)sweeps);
    }
    return true;
}

static void _distances(SdfGrid& r_grid)
{
    const size_t total = r_grid.total();
    std::vector<float>& dist2 = r_grid.dist2;
    std::vector<float>& dist = r_grid.dist;

    dist.resize(total);
    for (size_t i = 0; i < total; i++) dist[i] = dist2[i] == FLT_MAX ? FLT_MAX : std::sqrt(dist2[i]);
    std::vector<float>().swap(dist2);
}

static void _flood(SdfGrid& r_grid)
{
    const float voxel = r_grid.voxel;
    const uvec3 dims = r_grid.dims;
    const size_t sx = r_grid.row();
    const size_t sxy = r_grid.slice();
    const size_t total = r_grid.total();
    std::vector<float>& dist = r_grid.dist;
    std::vector<uint8_t>& state = r_grid.state;

    const float block = voxel * 0.8660254f;
    state.assign(total, UNKNOWN);
    for (size_t i = 0; i < total; i++) {
        if (dist[i] < block) state[i] = BLOCKER;
    }
    std::vector<uint32_t> stack;
    auto push = [&](size_t p_i) {
        if (state[p_i] != UNKNOWN) return;
        state[p_i] = OUTSIDE;
        stack.push_back((uint32_t)p_i);
    };
    for (uint32_t z = 0; z < dims.z; z++) {
        for (uint32_t y = 0; y < dims.y; y++) {
            for (uint32_t x = 0; x < dims.x; x++) {
                if (x == 0 || y == 0 || z == 0 || x + 1 == dims.x || y + 1 == dims.y || z + 1 == dims.z) push(x + y * sx + z * sxy);
            }
        }
    }
    while (!stack.empty()) {
        const size_t i = stack.back();
        stack.pop_back();
        const uint32_t x = (uint32_t)(i % sx);
        const uint32_t y = (uint32_t)((i / sx) % dims.y);
        const uint32_t z = (uint32_t)(i / sxy);
        if (x > 0) push(i - 1);
        if (x + 1 < dims.x) push(i + 1);
        if (y > 0) push(i - sx);
        if (y + 1 < dims.y) push(i + sx);
        if (z > 0) push(i - sxy);
        if (z + 1 < dims.z) push(i + sxy);
    }
}

static std::vector<uint32_t> _encode(SdfGrid& r_grid)
{
    const vec3 origin = r_grid.origin;
    const float voxel = r_grid.voxel;
    const uvec3 dims = r_grid.dims;
    const size_t sx = r_grid.row();
    const size_t sxy = r_grid.slice();
    const size_t total = r_grid.total();
    std::vector<uint16_t>& slots = r_grid.slots;
    std::vector<int8_t>& face_sign = r_grid.face_sign;
    std::vector<float>& dist = r_grid.dist;
    std::vector<uint8_t>& state = r_grid.state;

    const float unit = voxel / SdfCooker::UNITS_PER_VOXEL;
    std::vector<uint32_t> words(MESH_SDF_HEADER_WORDS + total, 0u);
    uint32_t* out = words.data() + MESH_SDF_HEADER_WORDS;
    for (uint32_t z = 0; z < dims.z; z++) {
        for (uint32_t y = 0; y < dims.y; y++) {
            for (uint32_t x = 0; x < dims.x; x++) {
                const size_t i = x + y * sx + z * sxy;
                float d = dist[i];
                if (state[i] == UNKNOWN) {
                    d = -d;
                } else if (state[i] == BLOCKER) {
                    uint32_t outside = 0, inside = 0;
                    auto vote = [&](size_t p_j) {
                        if (state[p_j] == OUTSIDE) outside++;
                        else if (state[p_j] == UNKNOWN) inside++;
                    };
                    if (x > 0) vote(i - 1);
                    if (x + 1 < dims.x) vote(i + 1);
                    if (y > 0) vote(i - sx);
                    if (y + 1 < dims.y) vote(i + sx);
                    if (z > 0) vote(i - sxy);
                    if (z + 1 < dims.z) vote(i + sxy);
                    if (inside && !outside) d = -d;
                    else if (!(outside && !inside)) d *= (float)face_sign[i];
                }
                dist[i] = std::min(d, 32767.0f * unit);
                const int32_t q = (int32_t)std::lround(std::clamp(d / unit, -32767.0f, 32767.0f));
                out[i] = ((uint32_t)q & MESH_SDF_DISTANCE_MASK) | ((uint32_t)slots[i] << MESH_SDF_SLOT_SHIFT);
            }
        }
    }

    MeshSdfHeader header{};
    header.origin = origin;
    header.voxel = voxel;
    header.dims = mesh_sdf_pack_dims(dims);
    header.data_offset = MESH_SDF_HEADER_WORDS;
    header.unit = unit;
    std::memcpy(words.data(), &header, sizeof(header));
    return words;
}

std::vector<uint32_t> SdfCooker::bake(const std::vector<vec3>& p_positions, const std::vector<uint32_t>& p_vertex_slots, const std::vector<uint32_t>& p_indices, const ImportStep* p_step, Stats& r_stats)
{
    r_stats = {};
    const size_t index_count = p_indices.size() - p_indices.size() % 3;
    if (index_count == 0 || p_positions.empty()) return {};

    SdfMesh mesh;
    _weld(p_positions, p_vertex_slots, p_indices, index_count, mesh);
    SdfGrid grid;
    _grid_fit(mesh, grid);
    const std::vector<uint32_t> source = _simplify(mesh, grid.voxel);
    if (source.empty()) return {};
    _report(p_step, SHARE_SIMPLIFY);
    if (_cancelled(p_step)) return {};

    const std::vector<SdfTri> tris = _triangles(mesh, source, grid);
    if (tris.empty()) return {};
    r_stats.source_tris = (uint32_t)tris.size();

    grid.dist2.assign(grid.total(), FLT_MAX);
    grid.closest.assign(grid.total(), vec3(0.0f));
    grid.slots.assign(grid.total(), 0u);
    grid.tri_of.assign(grid.total(), 0u);
    grid.face_sign.assign(grid.total(), 1);
    if (!_raster(tris, p_step, grid)) return {};
    _report(p_step, SHARE_RASTER);
    if (!_sweep(p_step, grid)) return {};
    std::vector<vec3>().swap(grid.closest);
    std::vector<uint32_t>().swap(grid.tri_of);

    _distances(grid);
    _flood(grid);
    std::vector<uint32_t> words = _encode(grid);
    _report(p_step, 1.0f);
    r_stats.voxel = grid.voxel;
    r_stats.dims = grid.dims;
    r_stats.words = (uint32_t)words.size();
    return words;
}

using namespace glm;

}
