#include <core/assets/mesh.h>
#include <core/assets/mesh_internal.h>
#include <algorithm>
#include <cstddef>
#include <cfloat>
#include <cstring>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>

namespace hh {

static uint32_t _expand_bits10(uint32_t p_v)
{
    p_v &= 1023u;
    p_v = (p_v | (p_v << 16)) & 0x030000FFu;
    p_v = (p_v | (p_v << 8)) & 0x0300F00Fu;
    p_v = (p_v | (p_v << 4)) & 0x030C30C3u;
    p_v = (p_v | (p_v << 2)) & 0x09249249u;
    return p_v;
}

static uint32_t _morton(vec3 p_point, vec3 p_min, vec3 p_extent)
{
    const vec3 n = clamp((p_point - p_min) / glm::max(p_extent, vec3(1e-6f)), 0.0f, 1.0f) * 1023.0f;
    return _expand_bits10((uint32_t)n.x) | (_expand_bits10((uint32_t)n.y) << 1) | (_expand_bits10((uint32_t)n.z) << 2);
}

static constexpr uint32_t OBB_SPIN_STEPS = 8;
static constexpr uint32_t OBB_EXTENT_MARGIN = 2;

static mat3 _obb_quat_axes(vec4 p_q)
{
    const vec4 q = normalize(p_q);
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    return mat3(
        vec3(1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + w * z), 2.0f * (x * z - w * y)),
        vec3(2.0f * (x * y - w * z), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + w * x)),
        vec3(2.0f * (x * z + w * y), 2.0f * (y * z - w * x), 1.0f - 2.0f * (x * x + y * y)));
}

static uint32_t _obb_quantize_rotation(const mat3& p_axes, mat3& r_axes)
{
    glm::quat q = glm::normalize(glm::quat_cast(p_axes));
    if (q.w < 0.0f) q = -q;
    int8_t b[4];
    const float c[4] = { q.x, q.y, q.z, q.w };
    for (uint32_t i = 0; i < 4; i++) b[i] = (int8_t)glm::clamp((int)std::lround(c[i] * 127.0f), -127, 127);
    if (b[0] == 0 && b[1] == 0 && b[2] == 0 && b[3] == 0) b[3] = 127;
    r_axes = _obb_quat_axes(vec4(b[0], b[1], b[2], b[3]));
    return (uint32_t)(uint8_t)b[0] | ((uint32_t)(uint8_t)b[1] << 8) | ((uint32_t)(uint8_t)b[2] << 16) | ((uint32_t)(uint8_t)b[3] << 24);
}

static mat3 _obb_pca(const std::vector<vec3>& p_points)
{
    vec3 mean(0.0f);
    for (const vec3& p : p_points) mean += p;
    mean /= (float)p_points.size();
    mat3 a(0.0f);
    for (const vec3& p : p_points) {
        const vec3 d = p - mean;
        a += glm::outerProduct(d, d);
    }
    mat3 v(1.0f);
    for (uint32_t sweep = 0; sweep < 32; sweep++) {
        const float off = a[1][0] * a[1][0] + a[2][0] * a[2][0] + a[2][1] * a[2][1];
        if (off < 1e-20f) break;
        static const int PAIRS[3][2] = { { 0, 1 }, { 0, 2 }, { 1, 2 } };
        for (const auto& pq : PAIRS) {
            const int p = pq[0], q = pq[1];
            if (std::fabs(a[q][p]) < 1e-30f) continue;
            const float theta = (a[q][q] - a[p][p]) / (2.0f * a[q][p]);
            const float t = (theta >= 0.0f ? 1.0f : -1.0f) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0f));
            const float c = 1.0f / std::sqrt(t * t + 1.0f);
            const float s = t * c;
            mat3 j(1.0f);
            j[p][p] = c;
            j[q][q] = c;
            j[q][p] = s;
            j[p][q] = -s;
            a = glm::transpose(j) * a * j;
            v = v * j;
        }
    }
    const vec3 eig(a[0][0], a[1][1], a[2][2]);
    int order[3] = { 0, 1, 2 };
    std::sort(order, order + 3, [&](int l, int r) { return eig[l] > eig[r]; });
    mat3 axes(normalize(v[order[0]]), normalize(v[order[1]]), vec3(0.0f));
    axes[2] = normalize(glm::cross(axes[0], axes[1]));
    axes[1] = glm::cross(axes[2], axes[0]);
    return axes;
}

static void _obb_extent(const std::vector<vec3>& p_points, const mat3& p_axes, vec3& r_min, vec3& r_max)
{
    r_min = vec3(FLT_MAX);
    r_max = vec3(-FLT_MAX);
    const mat3 t = glm::transpose(p_axes);
    for (const vec3& p : p_points) {
        const vec3 l = t * p;
        r_min = glm::min(r_min, l);
        r_max = glm::max(r_max, l);
    }
}

static void _meshlet_obb(const std::vector<vec3>& p_points, vec3 p_pos_min, vec3 p_pos_extent, uint32_t r_bounds[MESH_MESHLET_BOUNDS_WORDS])
{
    std::memset(r_bounds, 0, sizeof(uint32_t) * MESH_MESHLET_BOUNDS_WORDS);
    if (p_points.empty()) {
        r_bounds[3] = 127u << 24;
        return;
    }

    std::vector<mat3> candidates;
    candidates.push_back(mat3(1.0f));
    if (p_points.size() >= 3) {
        const mat3 pca = _obb_pca(p_points);
        for (uint32_t k = 0; k < OBB_SPIN_STEPS; k++) {
            const float angle = glm::half_pi<float>() * (float)k / (float)OBB_SPIN_STEPS;
            const mat3 spin = mat3(glm::rotate(mat4(1.0f), angle, pca[0]));
            candidates.push_back(spin * pca);
        }
    }

    float best_area = FLT_MAX;
    uint32_t best_rot = 0;
    mat3 best_axes(1.0f);
    for (const mat3& c : candidates) {
        mat3 axes;
        const uint32_t rot = _obb_quantize_rotation(c, axes);
        vec3 lo, hi;
        _obb_extent(p_points, axes, lo, hi);
        const vec3 e = hi - lo;
        const float area = e.x * e.y + e.y * e.z + e.z * e.x;
        if (area < best_area) {
            best_area = area;
            best_rot = rot;
            best_axes = axes;
        }
    }

    vec3 lo, hi;
    _obb_extent(p_points, best_axes, lo, hi);
    const vec3 center = best_axes * ((lo + hi) * 0.5f);
    u16vec3 cq(0);
    vec3 qcenter = p_pos_min;
    for (int i = 0; i < 3; i++) {
        if (p_pos_extent[i] <= 0.0f) continue;
        const float n = glm::clamp((center[i] - p_pos_min[i]) / p_pos_extent[i], 0.0f, 1.0f);
        cq[i] = (uint16_t)std::lround(n * 65535.0f);
        qcenter[i] = p_pos_min[i] + (float)cq[i] / 65535.0f * p_pos_extent[i];
    }

    vec3 half(0.0f);
    const mat3 t = glm::transpose(best_axes);
    for (const vec3& p : p_points) half = glm::max(half, glm::abs(t * (p - qcenter)));
    const float scale = length(p_pos_extent);
    u16vec3 hq(0);
    if (scale > 0.0f) {
        for (int i = 0; i < 3; i++) {
            const double q = std::ceil((double)half[i] / (double)scale * 65535.0) + OBB_EXTENT_MARGIN;
            hq[i] = (uint16_t)std::min(q, 65535.0);
        }
    }

    r_bounds[0] = (uint32_t)cq.x | ((uint32_t)cq.y << 16);
    r_bounds[1] = (uint32_t)cq.z | ((uint32_t)hq.x << 16);
    r_bounds[2] = (uint32_t)hq.y | ((uint32_t)hq.z << 16);
    r_bounds[3] = best_rot;
}

static const char* _split_meshlets(const std::vector<Meshlet>& p_in, const std::vector<uint32_t>& p_indices, uint32_t p_vertex_count, std::vector<Meshlet>& r_out)
{
    const uint32_t index_count = (uint32_t)p_indices.size();
    std::vector<uint32_t> stamp(p_vertex_count, UINT32_MAX);
    uint32_t chunk_id = 0;
    r_out.clear();
    r_out.reserve(p_in.size());
    for (const Meshlet& src : p_in) {
        if ((uint64_t)src.index_base + src.index_count > index_count) return "meshlet index range out of bounds";
        if (src.index_base % 3 != 0 || src.index_count % 3 != 0) return "meshlet index range not triangle aligned";
        if (src.index_count == 0) continue;
        if (src.index_count / 3 <= MESH_MESHLET_MAX_TRIS && src.index_count <= MESH_MESHLET_MAX_VERTS) {
            r_out.push_back(src);
            continue;
        }

        Meshlet chunk = src;
        chunk.index_count = 0;
        uint32_t chunk_verts = 0;
        chunk_id++;
        for (uint32_t i = 0; i < src.index_count; i += 3) {
            uint32_t fresh = 0;
            for (uint32_t k = 0; k < 3; k++) {
                if (stamp[p_indices[src.index_base + i + k]] != chunk_id) fresh++;
            }
            if (chunk.index_count / 3 + 1 > MESH_MESHLET_MAX_TRIS || chunk_verts + fresh > MESH_MESHLET_MAX_VERTS) {
                r_out.push_back(chunk);
                chunk.index_base += chunk.index_count;
                chunk.index_count = 0;
                chunk_verts = 0;
                chunk_id++;
            }
            for (uint32_t k = 0; k < 3; k++) {
                const uint32_t v = p_indices[src.index_base + i + k];
                if (stamp[v] != chunk_id) {
                    stamp[v] = chunk_id;
                    chunk_verts++;
                }
            }
            chunk.index_count += 3;
        }
        if (chunk.index_count) r_out.push_back(chunk);
    }
    return nullptr;
}

uint32_t mesh_lod_vertex_offset(const MeshData& p_data, const MeshPage& p_page, const MeshMeshlet& p_meshlet)
{
    const MeshPage& first = p_data.pages[p_data.lods[p_meshlet.lod].page_first];
    return p_page.vertex_first + p_meshlet.vertex_offset - first.vertex_first;
}

uint32_t mesh_lod_meshlet_index(const MeshData& p_data, uint32_t p_meshlet)
{
    return p_meshlet - p_data.pages[p_data.lods[p_data.meshlets[p_meshlet].lod].page_first].meshlet_first;
}

std::vector<MeshLod> mesh_gpu_lods(const MeshData& p_data)
{
    std::vector<MeshLod> lods = p_data.lods;
    for (MeshLod& lod : lods) {
        lod.vertex_count = 0;
        for (uint32_t p = lod.page_first; p < lod.page_first + lod.page_count; p++) lod.vertex_count += p_data.pages[p].vertex_count;
    }
    return lods;
}

static float _snorm16(uint32_t p_bits)
{
    return (float)(int16_t)(uint16_t)p_bits / 32767.0f;
}

static std::vector<uint32_t> _build_morphs(const MeshSource& p_src, const MeshData& p_data, const std::vector<uint32_t>& p_source_of)
{
    std::vector<uint32_t> words;
    if (p_src.morph_names.empty() || p_src.morphs.empty()) return words;

    std::vector<MeshMorphDelta> deltas = p_src.morphs;
    std::stable_sort(deltas.begin(), deltas.end(), [](const MeshMorphDelta& a, const MeshMorphDelta& b) { return a.vertex < b.vertex; });
    std::vector<uint32_t> first(p_src.positions.size() + 1, 0u);
    float scale = 0.0f;
    for (const MeshMorphDelta& d : deltas) {
        first[(size_t)d.vertex + 1]++;
        scale = std::max({ scale, std::abs(d.position.x), std::abs(d.position.y), std::abs(d.position.z) });
    }
    for (size_t v = 1; v < first.size(); v++) first[v] += first[v - 1];
    scale = std::max(scale, 1e-9f);

    std::string names;
    for (const std::string& n : p_src.morph_names) names.append(n).push_back('\0');
    names.resize((names.size() + 3) / 4 * 4, '\0');

    MeshMorphHeader h{};
    h.count = (uint32_t)p_src.morph_names.size();
    h.scale = scale;
    h.entries = MESH_MORPH_HEADER_WORDS + (uint32_t)p_source_of.size() + 1;
    h.name_bytes = (uint32_t)names.size();
    for (size_t l = 0; l < p_data.lods.size(); l++) h.lod_vertex[l] = p_data.pages[p_data.lods[l].page_first].vertex_first;

    words.resize(h.entries);
    uint32_t at = 0;
    for (size_t v = 0; v < p_source_of.size(); v++) {
        words[MESH_MORPH_HEADER_WORDS + v] = at;
        at += first[(size_t)p_source_of[v] + 1] - first[p_source_of[v]];
    }
    words[h.entries - 1] = at;
    h.entry_count = at;
    words.reserve((size_t)h.entries + (size_t)at * MESH_MORPH_ENTRY_WORDS + names.size() / 4);
    const auto snorm = [](float p_v, float p_max) { return (int32_t)glm::round(glm::clamp(p_v, -1.0f, 1.0f) * p_max); };
    for (uint32_t g : p_source_of) {
        for (uint32_t i = first[g]; i < first[(size_t)g + 1]; i++) {
            const MeshMorphDelta& d = deltas[i];
            const vec3 p = d.position / scale;
            const vec3 n = d.normal * 0.5f;
            words.push_back(((uint32_t)snorm(p.x, 32767.0f) & 0xFFFFu) | ((uint32_t)snorm(p.y, 32767.0f) << 16));
            words.push_back(((uint32_t)snorm(p.z, 32767.0f) & 0xFFFFu) | (d.morph << 16));
            words.push_back(((uint32_t)snorm(n.x, 511.0f) & 0x3FFu) | (((uint32_t)snorm(n.y, 511.0f) & 0x3FFu) << 10) | (((uint32_t)snorm(n.z, 511.0f) & 0x3FFu) << 20));
        }
    }
    std::memcpy(words.data(), &h, sizeof(h));
    const size_t names_at = words.size();
    words.resize(names_at + names.size() / 4);
    std::memcpy(words.data() + names_at, names.data(), names.size());
    return words;
}

static void _morph_reach(const std::vector<uint32_t>& p_words, const MeshMorphHeader& p_header, uint32_t p_vertex, vec3& r_lo, vec3& r_hi)
{
    r_lo = vec3(0.0f);
    r_hi = vec3(0.0f);
    for (uint32_t i = p_words[MESH_MORPH_HEADER_WORDS + p_vertex]; i < p_words[MESH_MORPH_HEADER_WORDS + p_vertex + 1]; i++) {
        const uint32_t* e = p_words.data() + p_header.entries + (size_t)i * MESH_MORPH_ENTRY_WORDS;
        const vec3 d = vec3(_snorm16(e[0]), _snorm16(e[0] >> 16), _snorm16(e[1])) * p_header.scale;
        r_lo += glm::min(d, vec3(0.0f));
        r_hi += glm::max(d, vec3(0.0f));
    }
}

std::vector<float> mesh_build_morph_radii(const MeshData& p_data)
{
    std::vector<float> radii;
    if (p_data.morphs.empty()) return radii;
    const MeshMorphHeader h = _morph_header(p_data.morphs);
    radii.assign(p_data.meshlets.size(), 0.0f);
    for (const MeshPage& page : p_data.pages) {
        for (uint32_t ci = page.meshlet_first; ci < page.meshlet_first + page.meshlet_count; ci++) {
            const MeshMeshlet& c = p_data.meshlets[ci];
            for (uint32_t v = 0; v < c.vertex_count; v++) {
                vec3 lo, hi;
                _morph_reach(p_data.morphs, h, page.vertex_first + c.vertex_offset + v, lo, hi);
                radii[ci] = std::max(radii[ci], length(glm::max(-lo, hi)));
            }
        }
    }
    return radii;
}

const char* mesh_build(const MeshSource& p_src, MeshData& r_data)
{
    r_data = {};
    const uint32_t vertex_count = (uint32_t)p_src.positions.size();
    if (vertex_count == 0 || p_src.attributes.size() != vertex_count) return "bad vertex streams";
    if (!p_src.skin.empty() && p_src.skin.size() != vertex_count) return "bad skin stream";
    if (p_src.indices.empty() || p_src.indices.size() % 3 != 0) return "bad index count";
    const uint32_t src_tri_count = (uint32_t)p_src.indices.size() / 3;
    if (p_src.tri_slots.size() != src_tri_count) return "bad triangle slot count";
    if (!p_src.tri_groups.empty() && p_src.tri_groups.size() != src_tri_count) return "bad triangle group count";
    if (p_src.slot_count == 0) return "mesh has no material slots";
    for (uint32_t v : p_src.indices) if (v >= vertex_count) return "index out of range";
    for (uint32_t s : p_src.tri_slots) if (s >= p_src.slot_count) return "triangle slot out of range";
    if (p_src.morph_names.size() > MESH_MAX_MORPHS) return "too many morphs";
    for (const MeshMorphDelta& d : p_src.morphs) if (d.vertex >= vertex_count || d.morph >= p_src.morph_names.size()) return "morph delta out of range";

    std::vector<MeshSourceLod> src_lods = p_src.lods;
    std::vector<Meshlet> input = p_src.meshlets;
    if (input.empty()) {
        input.push_back(Meshlet{ 0u, (uint32_t)p_src.indices.size(), p_src.bounds_sphere, 0u, 0u });
        src_lods = { MeshSourceLod{ 0u, 1u, 0.0f, 0u } };
    }
    if (src_lods.empty() || src_lods.size() > MESH_MAX_LODS) return "bad lod count";
    {
        uint32_t at = 0;
        for (uint32_t l = 0; l < (uint32_t)src_lods.size(); l++) {
            const MeshSourceLod& sl = src_lods[l];
            if (sl.meshlet_first != at || sl.meshlet_count == 0 || (uint64_t)sl.meshlet_first + sl.meshlet_count > input.size()) return "lod meshlet ranges are not contiguous";
            if ((sl.flags & MESH_LOD_FLAG_PROXY) && l + 1 != src_lods.size()) return "proxy must be the last lod";
            for (uint32_t i = sl.meshlet_first; i < sl.meshlet_first + sl.meshlet_count; i++) input[i].lod = l;
            at += sl.meshlet_count;
        }
        if (at != input.size()) return "lods do not cover the meshlets";
    }
    const uint32_t lod_count = (uint32_t)src_lods.size();

    std::vector<Meshlet> meshlets;
    if (const char* why = _split_meshlets(input, p_src.indices, vertex_count, meshlets)) return why;
    if (meshlets.empty()) return "mesh has no meshlets";

    const bool skinned = !p_src.skin.empty();
    const bool wide = p_src.slot_count > MESH_LOCAL_SLOT_OVERFLOW;
    const uint32_t meshlet_count = (uint32_t)meshlets.size();

    struct Local {
        uint32_t vertex_first, vertex_count;
        uint32_t tri_first, tri_count;
        uint32_t slot;
        uint8_t group;
        uint32_t bounds[MESH_MESHLET_BOUNDS_WORDS];
    };
    std::vector<Local> local(meshlet_count);
    std::vector<uint32_t> local_vertices;
    std::vector<uint32_t> source_of;
    std::vector<uint32_t> local_tris;
    std::vector<uint32_t> local_slots;
    local_vertices.reserve(p_src.indices.size() / 2);
    local_tris.reserve(p_src.indices.size() / 3);
    {
        std::vector<vec3> obb_points;
        obb_points.reserve(MESH_MESHLET_MAX_VERTS);
        std::vector<uint32_t> stamp(vertex_count, UINT32_MAX);
        std::vector<uint8_t> local_of(vertex_count, 0);
        for (uint32_t ci = 0; ci < meshlet_count; ci++) {
            const Meshlet& cl = meshlets[ci];
            Local& l = local[ci];
            l.vertex_first = (uint32_t)local_vertices.size();
            l.tri_first = (uint32_t)local_tris.size();
            l.tri_count = cl.index_count / 3;
            if (l.tri_count > MESH_MESHLET_MAX_TRIS) return "meshlet has too many triangles";
            uint32_t uniform = p_src.tri_slots[cl.index_base / 3];
            for (uint32_t i = 0; i < cl.index_count; i += 3) {
                uint32_t packed = 0;
                for (uint32_t k = 0; k < 3; k++) {
                    const uint32_t v = p_src.indices[cl.index_base + i + k];
                    if (stamp[v] != ci) {
                        const uint32_t n = (uint32_t)local_vertices.size() - l.vertex_first;
                        if (n >= MESH_MESHLET_MAX_VERTS) return "meshlet has too many unique vertices";
                        stamp[v] = ci;
                        local_of[v] = (uint8_t)n;
                        local_vertices.push_back(v);
                    }
                    packed |= (uint32_t)local_of[v] << (8 * k);
                }
                const uint32_t slot = p_src.tri_slots[(cl.index_base + i) / 3];
                local_tris.push_back(packed | (std::min(slot, MESH_LOCAL_SLOT_OVERFLOW) << 24));
                if (wide) local_slots.push_back(slot);
                if (slot != uniform) uniform = MESH_MESHLET_SLOT_MIXED;
            }
            l.vertex_count = (uint32_t)local_vertices.size() - l.vertex_first;
            l.group = p_src.tri_groups.empty() ? (uint8_t)MESH_GROUP_BODY : p_src.tri_groups[cl.index_base / 3];
            l.slot = uniform < MESH_LOCAL_SLOT_OVERFLOW ? uniform : MESH_MESHLET_SLOT_MIXED;

            obb_points.clear();
            for (uint32_t i = 0; i < l.vertex_count; i++) {
                const vec3 q = vec3(p_src.positions[local_vertices[l.vertex_first + i]].position);
                obb_points.push_back(p_src.pos_min + q / 65535.0f * p_src.pos_extent);
            }
            _meshlet_obb(obb_points, p_src.pos_min, p_src.pos_extent, l.bounds);
        }
    }

    auto meshlet_bytes = [&](uint32_t ci) {
        size_t b = sizeof(MeshMeshlet) + (size_t)local[ci].tri_count * sizeof(uint32_t) + (size_t)local[ci].vertex_count * sizeof(MeshletVertex);
        if (skinned) b += (size_t)local[ci].vertex_count * sizeof(SkinVertex);
        if (wide) b += (size_t)local[ci].tri_count * sizeof(uint32_t);
        return b;
    };

    std::vector<std::vector<uint32_t>> by_lod(lod_count);
    for (uint32_t ci = 0; ci < meshlet_count; ci++) by_lod[meshlets[ci].lod].push_back(ci);
    for (std::vector<uint32_t>& list : by_lod) {
        std::stable_sort(list.begin(), list.end(), [&](uint32_t a, uint32_t b) {
            if (local[a].group != local[b].group) return local[a].group < local[b].group;
            return _morton(vec3(meshlets[a].cull_sphere), p_src.pos_min, p_src.pos_extent) < _morton(vec3(meshlets[b].cull_sphere), p_src.pos_min, p_src.pos_extent);
        });
    }

    r_data.lods.resize(lod_count);
    const bool has_proxy = (src_lods.back().flags & MESH_LOD_FLAG_PROXY) != 0;
    const uint32_t tail_lods = has_proxy && lod_count > 1 ? 2u : 1u;
    for (uint32_t step = 0; step < lod_count; step++) {
        const uint32_t l = lod_count - 1 - step;
        MeshLod& out_lod = r_data.lods[l];
        out_lod.meshlet_first = (uint32_t)r_data.meshlets.size();
        out_lod.page_first = (uint32_t)r_data.pages.size();
        out_lod.error = l == 0 ? 0.0f : src_lods[l].error;
        out_lod.flags = src_lods[l].flags;
        const std::vector<uint32_t>& list = by_lod[l];
        size_t i = 0;
        uint32_t group_pages[MESH_GROUP_COUNT] = {};
        while (i < list.size()) {
            const uint8_t group = local[list[i]].group;
            MeshPage page{};
            page.meshlet_first = (uint32_t)r_data.meshlets.size();
            page.tri_first = (uint32_t)r_data.local_tris.size();
            page.vertex_first = (uint32_t)r_data.vertices.size();
            size_t page_bytes = 0;
            while (i < list.size()) {
                const uint32_t ci = list[i];
                const size_t bytes = meshlet_bytes(ci);
                if (local[ci].group != group || (page_bytes > 0 && page_bytes + bytes > MESH_PAGE_BYTES)) break;
                page_bytes += bytes;
                const Meshlet& c = meshlets[ci];
                const Local& lc = local[ci];
                MeshMeshlet out{};
                out.cull_sphere = c.cull_sphere;
                out.lod = l;
                out.tri_offset = (uint32_t)r_data.local_tris.size() - page.tri_first;
                out.vertex_offset = (uint32_t)r_data.vertices.size() - page.vertex_first;
                out.tri_count = lc.tri_count;
                out.vertex_count = lc.vertex_count;
                out.slot = lc.slot;
                std::memcpy(out.bounds, lc.bounds, sizeof(out.bounds));
                r_data.meshlets.push_back(out);
                r_data.local_tris.insert(r_data.local_tris.end(), local_tris.begin() + lc.tri_first, local_tris.begin() + lc.tri_first + lc.tri_count);
                if (wide) r_data.tri_slots.insert(r_data.tri_slots.end(), local_slots.begin() + lc.tri_first, local_slots.begin() + lc.tri_first + lc.tri_count);
                for (uint32_t v = 0; v < lc.vertex_count; v++) {
                    const uint32_t g = local_vertices[lc.vertex_first + v];
                    source_of.push_back(g);
                    r_data.vertices.push_back(MeshletVertex{ p_src.positions[g], p_src.attributes[g] });
                    if (skinned) r_data.skin.push_back(p_src.skin[g]);
                }
                out_lod.tri_count += lc.tri_count;
                i++;
            }
            page.meshlet_count = (uint32_t)r_data.meshlets.size() - page.meshlet_first;
            page.tri_count = (uint32_t)r_data.local_tris.size() - page.tri_first;
            page.vertex_count = (uint32_t)r_data.vertices.size() - page.vertex_first;
            if (group != MESH_GROUP_BODY && l == 0) r_data.header.hair_tri_count += page.tri_count;
            r_data.pages.push_back(page);
            group_pages[group]++;
        }
        const uint32_t far_pages = group_pages[MESH_GROUP_HAIR_FAR];
        const uint32_t near_pages = far_pages + group_pages[MESH_GROUP_HAIR_NEAR];
        const uint32_t hair_pages = near_pages + group_pages[MESH_GROUP_HAIR_REST];
        if (hair_pages <= MESH_LOD_HAIR_PAGES_MAX) {
            out_lod.flags |= hair_pages << MESH_LOD_HAIR_PAGES_SHIFT;
            out_lod.flags |= std::min(near_pages, MESH_LOD_HAIR_NEAR_MAX) << MESH_LOD_HAIR_NEAR_SHIFT;
            out_lod.flags |= std::min(far_pages, MESH_LOD_HAIR_FAR_MAX) << MESH_LOD_HAIR_FAR_SHIFT;
        }
        out_lod.meshlet_count = (uint32_t)r_data.meshlets.size() - out_lod.meshlet_first;
        out_lod.page_count = (uint32_t)r_data.pages.size() - out_lod.page_first;
        out_lod.vertex_count = (uint32_t)r_data.vertices.size() - r_data.pages[out_lod.page_first].vertex_first;
        if (step + 1 == tail_lods) r_data.header.root_page_count = (uint32_t)r_data.pages.size();
    }

    MeshPayloadHeader& h = r_data.header;
    h.flags = (uint32_t)((skinned ? MeshFlags::SKINNED : MeshFlags::NONE) | (wide ? MeshFlags::WIDE_SLOTS : MeshFlags::NONE));
    h.slot_count = p_src.slot_count;
    h.source_vertex_count = vertex_count;
    h.lod0_tri_count = r_data.lods[0].tri_count;
    h.meshlet_count = (uint32_t)r_data.meshlets.size();
    h.tri_count = (uint32_t)r_data.local_tris.size();
    h.vertex_count = (uint32_t)r_data.vertices.size();
    h.lod_count = lod_count;
    h.page_count = (uint32_t)r_data.pages.size();
    h.pos_min = p_src.pos_min;
    h.pos_extent = p_src.pos_extent;
    h.uv_min = p_src.uv_min;
    h.uv_extent = p_src.uv_extent;
    h.bounds_sphere = p_src.bounds_sphere;
    r_data.rig = p_src.rig;
    if (skinned) r_data.morphs = _build_morphs(p_src, r_data, source_of);
    h.morph_count = _morph_header(r_data.morphs).count;
    if (const char* why = mesh_validate_morphs(r_data.morphs, h.vertex_count)) return why;
    return mesh_validate(r_data);
}

std::vector<MeshJointBox> mesh_build_joint_boxes(const MeshData& p_data)
{
    std::vector<MeshJointBox> boxes;
    const MeshPayloadHeader& ph = p_data.header;
    const bool wide = p_data.wide_slots();
    const MeshMorphHeader morph = _morph_header(p_data.morphs);
    auto add = [&](uint32_t p_vertex, uint32_t p_slot) {
        if (p_vertex >= p_data.skin.size() || p_vertex >= p_data.vertices.size()) return;
        const SkinVertex& sv = p_data.skin[p_vertex];
        const vec3 pos = ph.pos_min + vec3(p_data.vertices[p_vertex].position.position) / 65535.0f * ph.pos_extent;
        vec3 reach_lo(0.0f), reach_hi(0.0f);
        if (morph.count) _morph_reach(p_data.morphs, morph, p_vertex, reach_lo, reach_hi);
        for (int k = 0; k < 4; k++) {
            if (sv.weights[k] == 0) continue;
            const uint32_t j = sv.joints[k];
            if (j >= boxes.size()) boxes.resize(j + 1, MeshJointBox{ vec3(FLT_MAX), vec3(-FLT_MAX), 0u });
            boxes[j].min = glm::min(boxes[j].min, pos + reach_lo);
            boxes[j].max = glm::max(boxes[j].max, pos + reach_hi);
            if (p_slot < 32u) boxes[j].slots |= 1u << p_slot;
        }
    };
    for (const MeshPage& page : p_data.pages) {
        for (uint32_t ci = page.meshlet_first; ci < page.meshlet_first + page.meshlet_count && ci < p_data.meshlets.size(); ci++) {
            const MeshMeshlet& cl = p_data.meshlets[ci];
            const uint32_t vertex_base = page.vertex_first + cl.vertex_offset;
            for (uint32_t t = 0; t < cl.tri_count; t++) {
                const uint32_t ti = page.tri_first + cl.tri_offset + t;
                if (ti >= p_data.local_tris.size()) break;
                const uint32_t lt = p_data.local_tris[ti];
                uint32_t slot = lt >> 24u;
                if (slot == MESH_LOCAL_SLOT_OVERFLOW && wide && ti < p_data.tri_slots.size()) slot = p_data.tri_slots[ti];
                add(vertex_base + (lt & 0xFFu), slot);
                add(vertex_base + ((lt >> 8u) & 0xFFu), slot);
                add(vertex_base + ((lt >> 16u) & 0xFFu), slot);
            }
        }
    }
    return boxes;
}

static i16vec2 _pack_normal(vec3 p_normal)
{
    const vec3 n = p_normal / std::max(std::abs(p_normal.x) + std::abs(p_normal.y) + std::abs(p_normal.z), 1e-12f);
    vec2 e(n.x, n.y);
    if (n.z < 0.0f) e = (1.0f - glm::abs(vec2(e.y, e.x))) * vec2(e.x >= 0.0f ? 1.0f : -1.0f, e.y >= 0.0f ? 1.0f : -1.0f);
    return i16vec2(glm::round(glm::clamp(e, -1.0f, 1.0f) * 32767.0f));
}

void mesh_reshape(MeshData& r_data, const std::vector<vec3>& p_positions, const std::vector<vec3>& p_normals)
{
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (const vec3& p : p_positions) {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    MeshPayloadHeader& h = r_data.header;
    h.pos_min = lo;
    h.pos_extent = hi - lo;
    h.bounds_sphere = vec4((lo + hi) * 0.5f, length(hi - lo) * 0.5f);
    const vec3 scale = 65535.0f / glm::max(h.pos_extent, vec3(1e-9f));
    for (size_t v = 0; v < p_positions.size(); v++) {
        r_data.vertices[v].position.position = u16vec3(glm::round(glm::clamp((p_positions[v] - lo) * scale, 0.0f, 65535.0f)));
        r_data.vertices[v].attributes.normal = _pack_normal(p_normals[v]);
    }

    std::vector<vec3> points;
    for (const MeshPage& page : r_data.pages) {
        for (uint32_t ci = page.meshlet_first; ci < page.meshlet_first + page.meshlet_count; ci++) {
            MeshMeshlet& c = r_data.meshlets[ci];
            points.clear();
            for (uint32_t v = 0; v < c.vertex_count; v++) points.push_back(mesh_position(r_data, page.vertex_first + c.vertex_offset + v));
            _meshlet_obb(points, h.pos_min, h.pos_extent, c.bounds);
            vec3 a(FLT_MAX), b(-FLT_MAX);
            for (const vec3& p : points) {
                a = glm::min(a, p);
                b = glm::max(b, p);
            }
            const vec3 center = (a + b) * 0.5f;
            float radius = 0.0f;
            for (const vec3& p : points) radius = std::max(radius, distance(p, center));
            c.cull_sphere = vec4(center, radius);
        }
    }
}

void mesh_append_morphs(MeshData& r_data, const std::vector<std::string>& p_names, const std::vector<MeshMorphDelta>& p_deltas)
{
    const MeshMorphHeader old = _morph_header(r_data.morphs);
    const std::vector<std::string> old_names = mesh_morph_names(r_data.morphs);
    MeshSource source;
    source.positions.resize(r_data.vertices.size());
    source.morph_names = old_names;
    source.morph_names.insert(source.morph_names.end(), p_names.begin(), p_names.end());
    source.morphs.reserve((size_t)old.entry_count + p_deltas.size());
    std::vector<uint32_t> source_of(r_data.vertices.size());
    for (uint32_t v = 0; v < (uint32_t)source_of.size(); v++) {
        source_of[v] = v;
        if (r_data.morphs.empty()) continue;
        for (uint32_t i = r_data.morphs[MESH_MORPH_HEADER_WORDS + v]; i < r_data.morphs[MESH_MORPH_HEADER_WORDS + v + 1]; i++) {
            const uint32_t* e = r_data.morphs.data() + old.entries + (size_t)i * MESH_MORPH_ENTRY_WORDS;
            const auto turn = [&](uint32_t p_shift) { return (float)((int32_t)(e[2] << (22u - p_shift)) >> 22) / 511.0f * 2.0f; };
            source.morphs.push_back({ v, e[1] >> 16, vec3(_snorm16(e[0]), _snorm16(e[0] >> 16), _snorm16(e[1])) * old.scale, vec3(turn(0), turn(10), turn(20)) });
        }
    }
    for (MeshMorphDelta d : p_deltas) {
        d.morph += (uint32_t)old_names.size();
        source.morphs.push_back(d);
    }
    r_data.morphs = _build_morphs(source, r_data, source_of);
    r_data.header.morph_count = (uint32_t)source.morph_names.size();
}

}
