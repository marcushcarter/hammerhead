#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/import/hair_cooker.h>
#include <editor/assets/import/mesh_cooker_internal.h>
#include <core/threading/jobs.h>
#include <core/assets/mesh.h>
#include <meshoptimizer.h>
#include <algorithm>
#include <cfloat>
#include <core/io/image_io.h>
#include <cmath>
#include <mutex>
#include <queue>
#include <numeric>
#include <vector>
#include <editor/assets/import/asset_import_tracker.h>
#include <utility>
#include <core/base/error.h>

namespace hh {

using namespace glm;

static constexpr float HAIR_SHADOW_NEAR = 0.18f;
static constexpr float HAIR_SHADOW_FAR = 0.06f;
static constexpr float HAIR_CARDS_KEPT[MESH_LOD_COUNT] = { 1.0f, 1.0f, 0.75f, 0.5f, 0.35f };
static constexpr float HAIR_LOD_RATIOS[MESH_LOD_COUNT] = { 1.0f, 0.5f, 0.3f, 0.18f, 0.12f };
static constexpr size_t HAIR_MIN_TRIS = 10000;
static constexpr size_t HAIR_MIN_CARDS = 50;
static constexpr float HAIR_CELLS = 72.0f;
static constexpr float HAIR_CELL_REPEAT = 0.25f;
static constexpr float HAIR_CELL_OUTER = 2.0f;
static constexpr size_t HAIR_GAP_SAMPLES = 512;
static constexpr uint32_t HAIR_VIEWS = 64;
static constexpr int32_t HAIR_VIEW_SIZE = 512;
static constexpr int32_t HAIR_COVERAGE_SIZE = 512;
static constexpr uint32_t HAIR_SEEN_MIN = 2;
static constexpr float HAIR_SEEN_SHARE = 0.02f;
static constexpr float HAIR_STRIP_THIN = 0.42f;

std::vector<std::vector<uint32_t>> hair_rank_cards(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_hair)
{
    const size_t tri_count = p_hair.size() / 3;
    if (tri_count < HAIR_MIN_TRIS) return {};

    std::vector<uint32_t> parent(p_verts.size());
    std::iota(parent.begin(), parent.end(), 0u);
    const auto root = [&](uint32_t p_vertex) {
        while (parent[p_vertex] != p_vertex) p_vertex = parent[p_vertex] = parent[parent[p_vertex]];
        return p_vertex;
    };
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (size_t t = 0; t < tri_count; t++) {
        const uint32_t a = root(p_hair[t * 3]);
        parent[root(p_hair[t * 3 + 1])] = a;
        parent[root(p_hair[t * 3 + 2])] = a;
        for (size_t k = 0; k < 3; k++) {
            lo = min(lo, p_verts[p_hair[t * 3 + k]].p);
            hi = max(hi, p_verts[p_hair[t * 3 + k]].p);
        }
    }

    struct Card {
        std::vector<uint32_t> tris;
        std::vector<uint32_t> cells;
    };
    std::vector<Card> cards;
    std::vector<uint32_t> card_of(p_verts.size(), UINT32_MAX);
    for (size_t t = 0; t < tri_count; t++) {
        uint32_t& card = card_of[root(p_hair[t * 3])];
        if (card == UINT32_MAX) {
            card = (uint32_t)cards.size();
            cards.emplace_back();
        }
        cards[card].tris.push_back((uint32_t)t);
    }
    if (cards.size() < HAIR_MIN_CARDS) return {};

    const float cell = std::max(length(hi - lo) / HAIR_CELLS, 1e-6f);
    const uvec3 dims = uvec3((hi - lo) / cell) + 3u;
    const auto cell_of = [&](const vec3& p_point) {
        const uvec3 c = uvec3((p_point - lo) / cell) + 1u;
        return c.x + dims.x * (c.y + dims.y * c.z);
    };
    std::vector<uint8_t> filled((size_t)dims.x * dims.y * dims.z, 0);
    for (Card& card : cards) {
        for (uint32_t t : card.tris) {
            const vec3& a = p_verts[p_hair[t * 3]].p;
            const vec3& b = p_verts[p_hair[t * 3 + 1]].p;
            const vec3& c = p_verts[p_hair[t * 3 + 2]].p;
            for (const vec3& point : { a, b, c, (a + b + c) / 3.0f }) card.cells.push_back(cell_of(point));
        }
        std::sort(card.cells.begin(), card.cells.end());
        card.cells.erase(std::unique(card.cells.begin(), card.cells.end()), card.cells.end());
        for (uint32_t c : card.cells) filled[c] = 1;
    }
    std::vector<float> worth(filled.size(), 0.0f);
    const uint32_t layer = dims.x * dims.y;
    for (size_t c = layer; c + layer < filled.size(); c++) {
        if (!filled[c]) continue;
        const bool inner = filled[c - 1] && filled[c + 1] && filled[c - dims.x] && filled[c + dims.x] && filled[c - layer] && filled[c + layer];
        worth[c] = inner ? 1.0f : HAIR_CELL_OUTER;
    }

    const auto gain = [&](uint32_t p_card) {
        float sum = 0.0f;
        const uint32_t* cells = cards[p_card].cells.data();
        const float* values = worth.data();
        const size_t cell_count = cards[p_card].cells.size();
        for (size_t i = 0; i < cell_count; i++) sum += values[cells[i]];
        return sum / (float)cards[p_card].tris.size();
    };
    std::priority_queue<std::pair<float, uint32_t>> queue;
    for (uint32_t c = 0; c < (uint32_t)cards.size(); c++) queue.push({ gain(c), c });

    std::vector<std::vector<uint32_t>> ranked;
    ranked.reserve(cards.size());
    while (!queue.empty()) {
        const uint32_t card = queue.top().second;
        queue.pop();
        const float now = gain(card);
        if (!queue.empty() && now < queue.top().first) {
            queue.push({ now, card });
            continue;
        }
        for (uint32_t c : cards[card].cells) worth[c] *= HAIR_CELL_REPEAT;
        std::vector<uint32_t>& out = ranked.emplace_back();
        for (uint32_t t : cards[card].tris) out.insert(out.end(), p_hair.begin() + t * 3, p_hair.begin() + t * 3 + 3);
    }
    return ranked;
}

struct HairCoverage
{
    std::vector<float> texels;
    int32_t width = 0;
    int32_t height = 0;
};

static HairCoverage _hair_coverage(const MeshCooker::HairMask& p_mask)
{
    HairCoverage out;
    if (p_mask.image.empty()) return out;
    auto img = ImageIO::load_from_file<uint8_t, 4>(p_mask.image.wstring());
    if (!img.valid()) return out;
    float table[256];
    for (uint32_t i = 0; i < 256; i++) {
        const float c = std::min((float)i / 255.0f / std::max(2.0f * p_mask.cutoff, 1e-3f), 1.0f);
        table[i] = p_mask.strips ? 1.0f - std::pow(1.0f - std::min(c, 0.995f), HAIR_STRIP_THIN) : c;
    }
    const int32_t width = (int32_t)img.width;
    const int32_t height = (int32_t)img.height;
    out.width = std::min(width, HAIR_COVERAGE_SIZE);
    out.height = std::min(height, HAIR_COVERAGE_SIZE);
    out.texels.resize((size_t)out.width * out.height);
    const uint8_t* px = reinterpret_cast<const uint8_t*>(img.pixels) + std::min(p_mask.channel, 3u);
    float* texels = out.texels.data();
    for (int32_t y = 0; y < out.height; y++) {
        const int32_t y0 = y * height / out.height, y1 = (y + 1) * height / out.height;
        for (int32_t x = 0; x < out.width; x++) {
            const int32_t x0 = x * width / out.width, x1 = (x + 1) * width / out.width;
            float sum = 0.0f;
            for (int32_t sy = y0; sy < y1; sy++) {
                for (int32_t sx = x0; sx < x1; sx++) sum += table[px[((size_t)sy * width + sx) * 4]];
            }
            texels[y * out.width + x] = sum / (float)((y1 - y0) * (x1 - x0));
        }
    }
    ImageIO::free_image(img);
    return out;
}

struct HairTri
{
    float p[9];
    float uv[6];
    const HairCoverage* coverage;
};

struct HairView
{
    vec3 center;
    vec3 right;
    vec3 up;
    vec3 forward;
    float scale;
    uint32_t seed;
};

static float _hair_hash(uint32_t p_a, uint32_t p_b)
{
    uint32_t h = p_a * 0x9E3779B1u ^ p_b * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (float)h / 4294967296.0f;
}

static int32_t _hair_texel(float p_uv, int32_t p_size)
{
    const int32_t t = (int32_t)((p_uv - std::floor(p_uv)) * (float)p_size);
    return t < p_size ? t : p_size - 1;
}

static void _hair_view_draw(const HairView& p_view, const std::vector<HairTri>& p_tris, float* r_depth, int32_t* r_ids, uint32_t* r_covered)
{
    constexpr int32_t SIZE = HAIR_VIEW_SIZE;
    const float half = (float)SIZE * 0.5f;
    const float axes[9] = { p_view.right.x, p_view.right.y, p_view.right.z, p_view.up.x, p_view.up.y, p_view.up.z, p_view.forward.x, p_view.forward.y, p_view.forward.z };
    const float center[3] = { p_view.center.x, p_view.center.y, p_view.center.z };
    const HairTri* tris = p_tris.data();
    const int32_t count = (int32_t)p_tris.size();
    for (int32_t t = 0; t < count; t++) {
        const HairTri& tri = tris[t];
        float x[3], y[3], z[3];
        for (int32_t k = 0; k < 3; k++) {
            const float px = tri.p[k * 3] - center[0], py = tri.p[k * 3 + 1] - center[1], pz = tri.p[k * 3 + 2] - center[2];
            x[k] = (px * axes[0] + py * axes[1] + pz * axes[2]) * p_view.scale + half;
            y[k] = (px * axes[3] + py * axes[4] + pz * axes[5]) * p_view.scale + half;
            z[k] = px * axes[6] + py * axes[7] + pz * axes[8];
        }
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
        if (area < 1e-7f && area > -1e-7f) continue;
        const float inv = 1.0f / area;
        const int32_t x0 = std::max((int32_t)std::min({ x[0], x[1], x[2] }), 0), x1 = std::min((int32_t)std::max({ x[0], x[1], x[2] }), SIZE - 1);
        const int32_t y0 = std::max((int32_t)std::min({ y[0], y[1], y[2] }), 0), y1 = std::min((int32_t)std::max({ y[0], y[1], y[2] }), SIZE - 1);
        const float* texels = tri.coverage ? tri.coverage->texels.data() : nullptr;
        for (int32_t iy = y0; iy <= y1; iy++) {
            for (int32_t ix = x0; ix <= x1; ix++) {
                const float px = (float)ix + 0.5f, py = (float)iy + 0.5f;
                const float b = ((px - x[0]) * (y[2] - y[0]) - (py - y[0]) * (x[2] - x[0])) * inv;
                const float c = ((x[1] - x[0]) * (py - y[0]) - (y[1] - y[0]) * (px - x[0])) * inv;
                const float a = 1.0f - b - c;
                if (a < 0.0f || b < 0.0f || c < 0.0f) continue;
                if (r_covered) r_covered[t]++;
                const int32_t at = iy * SIZE + ix;
                const float depth = a * z[0] + b * z[1] + c * z[2];
                if (depth >= r_depth[at]) continue;
                if (texels) {
                    const int32_t tx = _hair_texel(a * tri.uv[0] + b * tri.uv[2] + c * tri.uv[4], tri.coverage->width);
                    const int32_t ty = _hair_texel(a * tri.uv[1] + b * tri.uv[3] + c * tri.uv[5], tri.coverage->height);
                    if (texels[ty * tri.coverage->width + tx] < _hair_hash((uint32_t)at + p_view.seed * 7919u, (uint32_t)t)) continue;
                }
                r_depth[at] = depth;
                r_ids[at] = r_covered ? t : -1;
            }
        }
    }
}

static uint32_t _main_joint(const SkinVertex& p_skin)
{
    uint32_t best = 0;
    for (uint32_t k = 1; k < 4; k++) {
        if (p_skin.weights[k] > p_skin.weights[best]) best = k;
    }
    return p_skin.joints[best];
}

bool hair_unbury(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_body, const GatheredMesh& p_src, const ImportStep& p_step, std::vector<uint32_t>& r_hair)
{
    const size_t tri_count = r_hair.size() / 3;
    if (tri_count < HAIR_MIN_TRIS) return true;
    std::vector<HairCoverage> coverage(p_src.hair_masks.size());
    for (size_t i = 0; i < coverage.size(); i++) coverage[i] = _hair_coverage(p_src.hair_masks[i]);

    const auto tri_make = [&](const uint32_t* p_indices, const HairCoverage* p_coverage) {
        HairTri tri{};
        for (uint32_t k = 0; k < 3; k++) {
            const SrcVert& v = p_verts[p_indices[k]];
            for (int c = 0; c < 3; c++) tri.p[k * 3 + c] = v.p[c];
            for (int c = 0; c < 2; c++) tri.uv[k * 2 + c] = v.uv[c];
        }
        tri.coverage = p_coverage;
        return tri;
    };
    std::vector<HairTri> hair;
    hair.reserve(tri_count);
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (size_t t = 0; t < tri_count; t++) {
        const uint32_t slot = p_src.vertex_slots[r_hair[t * 3]];
        if (slot >= coverage.size() || coverage[slot].texels.empty()) return true;
        hair.push_back(tri_make(&r_hair[t * 3], &coverage[slot]));
        for (size_t k = 0; k < 3; k++) {
            lo = min(lo, p_verts[r_hair[t * 3 + k]].p);
            hi = max(hi, p_verts[r_hair[t * 3 + k]].p);
        }
    }

    std::vector<HairTri> blockers;
    const std::vector<SkinVertex>& skin = p_src.skin_vertices;
    std::vector<uint8_t> hair_joints(MESH_MAX_JOINTS, 0);
    if (!skin.empty()) {
        std::vector<uint32_t> uses(MESH_MAX_JOINTS, 0);
        for (uint32_t v : r_hair) uses[std::min(_main_joint(skin[v]), MESH_MAX_JOINTS - 1)]++;
        for (size_t j = 0; j < uses.size(); j++) hair_joints[j] = uses[j] * 10 > r_hair.size();
    }
    for (size_t i = 0; i + 2 < p_body.size(); i += 3) {
        bool attached = true;
        for (size_t k = 0; k < 3 && !skin.empty(); k++) attached = attached && hair_joints[std::min(_main_joint(skin[p_body[i + k]]), MESH_MAX_JOINTS - 1)];
        if (attached) blockers.push_back(tri_make(&p_body[i], nullptr));
    }

    std::vector<uint32_t> seen(tri_count, 0);
    std::vector<uint32_t> covered(tri_count, 0);
    std::mutex merge;
    const float radius = std::max(length(hi - lo) * 0.5f, 1e-4f);
    job_system().parallel_for(HAIR_VIEWS, 1, [&](uint32_t p_view) {
        if (p_step.cancelled()) return;
        const float y = 1.0f - 2.0f * ((float)p_view + 0.5f) / (float)HAIR_VIEWS;
        const float ring = std::sqrt(1.0f - y * y);
        const float turn = (float)p_view * 2.39996323f;
        HairView view;
        view.center = (lo + hi) * 0.5f;
        view.forward = vec3(ring * std::cos(turn), y, ring * std::sin(turn));
        view.right = normalize(cross(vec3(0.0f, 1.0f, 0.0f), view.forward));
        view.up = cross(view.forward, view.right);
        view.scale = (float)HAIR_VIEW_SIZE * 0.5f / radius;
        view.seed = p_view + 1;
        std::vector<float> depth((size_t)HAIR_VIEW_SIZE * HAIR_VIEW_SIZE, FLT_MAX);
        std::vector<int32_t> ids(depth.size(), -1);
        std::vector<uint32_t> view_covered(tri_count, 0);
        _hair_view_draw(view, blockers, depth.data(), ids.data(), nullptr);
        _hair_view_draw(view, hair, depth.data(), ids.data(), view_covered.data());
        const std::lock_guard<std::mutex> lock(merge);
        for (int32_t id : ids) {
            if (id >= 0) seen[id]++;
        }
        for (size_t t = 0; t < tri_count; t++) covered[t] += view_covered[t];
    }, JobPriority::LOW, "Hair Visibility");
    if (p_step.cancelled()) return false;

    std::vector<uint32_t> kept;
    kept.reserve(r_hair.size());
    for (size_t t = 0; t < tri_count; t++) {
        if (seen[t] <= HAIR_SEEN_MIN && (float)seen[t] < (float)covered[t] * HAIR_SEEN_SHARE) continue;
        kept.insert(kept.end(), r_hair.begin() + t * 3, r_hair.begin() + t * 3 + 3);
    }
    log_write("MeshCooker: %zu of %zu hair triangles are buried and were removed.", tri_count - kept.size() / 3, tri_count);
    r_hair = std::move(kept);
    return true;
}

static float _hair_gap(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_kept, const std::vector<uint32_t>& p_dropped)
{
    if (p_kept.empty() || p_dropped.empty()) return 0.0f;
    std::vector<float> kept;
    kept.reserve(p_kept.size());
    for (size_t k = 0; k < p_kept.size(); k += 3) {
        const vec3& p = p_verts[p_kept[k]].p;
        kept.insert(kept.end(), { p.x, p.y, p.z });
    }
    const float* first = kept.data();
    const float* last = first + kept.size();
    const size_t step = std::max<size_t>(p_dropped.size() / HAIR_GAP_SAMPLES, 1);
    float sum = 0.0f;
    size_t count = 0;
    for (size_t i = 0; i < p_dropped.size(); i += step) {
        const vec3 p = p_verts[p_dropped[i]].p;
        float best = FLT_MAX;
        for (const float* k = first; k < last; k += 3) {
            const float x = k[0] - p.x, y = k[1] - p.y, z = k[2] - p.z;
            const float d = x * x + y * y + z * z;
            if (d < best) best = d;
        }
        sum += std::sqrt(best);
        count++;
    }
    return sum / (float)count;
}

float hair_lod(const std::vector<SrcVert>& p_verts, const std::vector<std::vector<uint32_t>>& p_cards, size_t p_tri_count, size_t p_source_tris, uint32_t p_lod, LodParts& r_parts)
{
    const size_t kept = (size_t)((double)p_tri_count * HAIR_CARDS_KEPT[p_lod]);
    const size_t near_budget = (size_t)((double)p_source_tris * HAIR_SHADOW_NEAR);
    const size_t far_budget = (size_t)((double)p_source_tris * HAIR_SHADOW_FAR);
    std::vector<uint32_t> all, dropped;
    size_t used = 0;
    for (const std::vector<uint32_t>& card : p_cards) {
        used += card.size() / 3;
        if (used > kept) {
            dropped.insert(dropped.end(), card.begin(), card.end());
            continue;
        }
        std::vector<uint32_t>& part = r_parts[used <= far_budget ? MESH_GROUP_HAIR_FAR : used <= near_budget ? MESH_GROUP_HAIR_NEAR : MESH_GROUP_HAIR_REST];
        part.insert(part.end(), card.begin(), card.end());
        all.insert(all.end(), card.begin(), card.end());
    }
    float error = _hair_gap(p_verts, all, dropped);
    const float ratio = HAIR_LOD_RATIOS[p_lod] / HAIR_CARDS_KEPT[p_lod];
    for (size_t group = MESH_GROUP_HAIR_FAR; group < r_parts.size(); group++) {
        std::vector<uint32_t>& part = r_parts[group];
        if (part.empty()) continue;
        if (ratio < 1.0f) {
            std::vector<uint32_t> out(part.size());
            float simplified = 0.0f;
            const size_t target = (size_t)((double)(part.size() / 3) * ratio) * 3;
            out.resize(meshopt_simplifyWithAttributes(out.data(), part.data(), part.size(), &p_verts[0].p.x, p_verts.size(), sizeof(SrcVert), &p_verts[0].n.x, sizeof(SrcVert),
                SIMPLIFY_ATTRIBUTE_WEIGHTS, SIMPLIFY_ATTRIBUTE_COUNT, nullptr, target, FLT_MAX, meshopt_SimplifyErrorAbsolute, &simplified));
            part = std::move(out);
            error = std::max(error, simplified);
        }
        if (!part.empty()) meshopt_optimizeVertexCache(part.data(), part.data(), part.size(), p_verts.size());
    }
    return error;
}

}
