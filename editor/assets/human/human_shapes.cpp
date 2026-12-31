#include <editor/assets/human/human_shapes.h>
#include <core/base/error.h>
#include <core/base/hash.h>
#include <core/io/embedded_resource.h>
#include <editor/assets/builtin/builtin_meshes.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace hh {

struct ShapesHeader
{
    uint32_t magic;
    uint32_t version;
    uint32_t corners;
    uint32_t dense;
    uint32_t points;
    uint32_t joints;
    uint32_t name_bytes;
    uint32_t chest_corners;
    uint32_t chest_count;
    uint32_t part_count;
    uint32_t spots;
    uint32_t _pad;
    vec3 pivot;
    float top;
};
static_assert(sizeof(ShapesHeader) == 64, "ShapesHeader must match make_human.py");

static constexpr float MATCH_CELL = 0.001f;
static constexpr float MATCH_DISTANCE = 5e-5f;
static constexpr float MORPH_MIN_MOVE = 1e-5f;
static constexpr float MORPH_MIN_TURN = 0.004f;
static constexpr float HEIGHT_PARAM_MIN = -0.5f;
static constexpr float HEIGHT_PARAM_MAX = 1.25f;
static constexpr float SOURCE_AGE = 0.01f;
static constexpr float SOURCE_HEIGHT = 0.5f;

const HumanShapes& HumanShapes::get()
{
    static const HumanShapes shapes = [] {
        HumanShapes s;
        if (!s._load()) {
            log_write("HumanShapes: the body shapes are missing from this build");
            s = {};
        }
        return s;
    }();
    return shapes;
}

uint32_t HumanShapes::hash(const HumanAsset& p_asset)
{
    const HumanPhenotype& p = p_asset.phenotype;
    const HumanBody& b = p_asset.body;
    if (p == HumanPhenotype{} && b == HumanBody{}) return 0;
    uint64_t h = hash_fnv_step(HASH_FNV_OFFSET, VERSION);
    for (const float v : { p.gender, p.age, p.muscle, p.weight, p.height, p.proportions, b.chest_size, b.chest_firmness }) h = hash_fnv_step(h, std::bit_cast<uint32_t>(v));
    for (const float v : b.parts) h = hash_fnv_step(h, std::bit_cast<uint32_t>(v));
    const uint32_t folded = (uint32_t)(h ^ (h >> 32));
    return folded ? folded : 1u;
}

bool HumanShapes::_load()
{
    const EmbeddedResource::Blob blob = EmbeddedResource::load(L"HUMAN_SHAPES_BIN");
    ShapesHeader h{};
    if (!blob || blob.size < sizeof(h)) return false;
    const uint8_t* at = static_cast<const uint8_t*>(blob.data);
    std::memcpy(&h, at, sizeof(h));
    at += sizeof(h);
    const uint32_t total = h.dense + h.chest_count + h.part_count;
    const uint32_t extra = h.chest_count + h.part_count;
    const size_t packed_count = (size_t)h.points * h.dense * 3;
    const size_t floats = (size_t)h.corners * h.dense + (size_t)h.chest_corners * h.chest_count + (size_t)total * (5 + (size_t)h.joints * 3) + (size_t)h.points * 3;
    const size_t bytes = sizeof(h) + floats * sizeof(float) + h.name_bytes + extra * sizeof(uint32_t) + packed_count * sizeof(int16_t) + (size_t)h.spots * 4 * sizeof(int16_t);
    if (h.magic != MAGIC || h.version != VERSION || h.corners != CORNERS || h.chest_corners != CHEST_CORNERS || h.part_count != HumanBody::PART_COUNT * 2 || h.dense == 0 || blob.size != bytes) return false;

    const auto take = [&](auto& r_out, size_t p_count) {
        r_out.resize(p_count);
        std::memcpy(r_out.data(), at, p_count * sizeof(r_out[0]));
        at += p_count * sizeof(r_out[0]);
    };
    std::vector<float> scale;
    std::vector<int16_t> packed, spot_moves;
    std::vector<uint32_t> spot_counts;
    std::vector<uint16_t> spot_points;
    take(corners, (size_t)h.corners * h.dense);
    take(chest, (size_t)h.chest_corners * h.chest_count);
    take(scale, total);
    take(head, total);
    take(joint_moves, (size_t)total * h.joints);
    take(base, h.points);
    const char* text = reinterpret_cast<const char*>(at);
    for (size_t i = 0, end = 0; i < h.joints && end < h.name_bytes; i++) {
        const size_t length = strnlen(text + end, h.name_bytes - end);
        joints.emplace_back(text + end, length);
        end += length + 1;
    }
    at += h.name_bytes;
    take(spot_counts, extra);
    take(packed, packed_count);
    take(spot_moves, (size_t)h.spots * 3);
    take(spot_points, h.spots);
    if (joints.size() != h.joints) return false;

    count = total;
    dense = h.dense;
    chest_count = h.chest_count;
    points = h.points;
    pivot = h.pivot;
    top = h.top;
    moves.assign((size_t)points * count, vec3(0.0f));
    const auto unpack = [&](const int16_t* p_from, uint32_t p_point, uint32_t p_shape) { moves[(size_t)p_point * count + p_shape] = vec3(p_from[0], p_from[1], p_from[2]) / 32767.0f * scale[p_shape]; };
    for (uint32_t p = 0; p < points; p++) for (uint32_t i = 0; i < dense; i++) unpack(&packed[((size_t)p * dense + i) * 3], p, i);
    size_t spot = 0;
    for (uint32_t i = 0; i < extra; i++) {
        for (uint32_t k = 0; k < spot_counts[i]; k++, spot++) {
            if (spot >= h.spots || spot_points[spot] >= points) return false;
            unpack(&spot_moves[spot * 3], spot_points[spot], dense + i);
        }
    }
    rest = _weights(HumanAsset{});
    return true;
}

static float _two(float p_t, uint32_t p_i)
{
    return p_i ? p_t : 1.0f - p_t;
}

static float _three(float p_t, uint32_t p_i)
{
    if (p_t < 0.5f) return p_i == 2 ? 0.0f : _two(p_t * 2.0f, p_i);
    return p_i == 0 ? 0.0f : _two(p_t * 2.0f - 1.0f, p_i - 1);
}

static std::vector<float> _blend(const HumanShapes& p_shapes, const HumanPhenotype& p_phenotype, float p_age, float p_height)
{
    std::vector<float> out(p_shapes.count, 0.0f);
    const uint32_t dense = p_shapes.dense;
    for (uint32_t c = 0; c < HumanShapes::CORNERS; c++) {
        const float w = _two(p_phenotype.gender, c / 72) * _two(p_age, c / 36 % 2) * _three(p_phenotype.muscle, c / 12 % 3) * _three(p_phenotype.weight, c / 4 % 3) * _two(p_height, c / 2 % 2) * _two(p_phenotype.proportions, c % 2);
        if (w == 0.0f) continue;
        for (uint32_t i = 0; i < dense; i++) out[i] += w * p_shapes.corners[(size_t)c * dense + i];
    }
    return out;
}

static void _body_weights(const HumanShapes& p_shapes, const HumanAsset& p_asset, float p_age, std::vector<float>& r_weights)
{
    const HumanPhenotype& p = p_asset.phenotype;
    const HumanBody& b = p_asset.body;
    float* chest = r_weights.data() + p_shapes.dense;
    for (uint32_t c = 0; c < HumanShapes::CHEST_CORNERS; c++) {
        const uint32_t step = c % 8 < 4 ? c % 8 : c % 8 + 1;
        const float w = p.gender * _two(p_age, c / 72) * _three(p.muscle, c / 24 % 3) * _three(p.weight, c / 8 % 3) * _three(b.chest_size, step / 3) * _three(b.chest_firmness, step % 3);
        if (w == 0.0f) continue;
        for (uint32_t i = 0; i < p_shapes.chest_count; i++) chest[i] += w * p_shapes.chest[(size_t)c * p_shapes.chest_count + i];
    }
    float* parts = chest + p_shapes.chest_count;
    for (size_t i = 0; i < HumanBody::PART_COUNT; i++) parts[i * 2 + (b.parts[i] < 0.0f ? 1 : 0)] = std::abs(b.parts[i]);
}

std::vector<float> HumanShapes::_weights(const HumanAsset& p_asset) const
{
    const HumanPhenotype& p_phenotype = p_asset.phenotype;
    const auto lift = [&](const std::vector<float>& p_weights) {
        float at = 0.0f;
        for (uint32_t i = 0; i < count; i++) at += p_weights[i] * (head[i].y + head[i].w * (top - pivot.y));
        return at;
    };
    const float age = (p_phenotype.age - HumanPhenotype::AGE_MIN) / (HumanPhenotype::AGE_MAX - HumanPhenotype::AGE_MIN);
    std::vector<float> small = _blend(*this, p_phenotype, age, 0.0f);
    std::vector<float> tall = _blend(*this, p_phenotype, age, 1.0f);
    _body_weights(*this, p_asset, age, small);
    _body_weights(*this, p_asset, age, tall);
    const float low = lift(small);
    const float wanted = p_phenotype.height * 0.01f - top + lift(_blend(*this, HumanPhenotype{}, SOURCE_AGE, SOURCE_HEIGHT));
    const float t = glm::clamp((wanted - low) / std::max(lift(tall) - low, 1e-4f), HEIGHT_PARAM_MIN, HEIGHT_PARAM_MAX);
    std::vector<float> out(count);
    for (uint32_t i = 0; i < count; i++) out[i] = glm::mix(small[i], tall[i], t);
    return out;
}

HumanShape HumanShapes::shape(const HumanAsset& p_asset) const
{
    HumanShape s;
    s.weights = _weights(p_asset);
    for (uint32_t i = 0; i < count; i++) {
        s.weights[i] -= rest[i];
        s.shift += s.weights[i] * vec3(head[i]);
        s.size += s.weights[i] * head[i].w;
    }
    return s;
}

std::vector<vec3> HumanShapes::_points(const std::vector<float>& p_weights) const
{
    std::vector<vec3> out = base;
    for (uint32_t p = 0; p < points; p++) {
        const vec3* m = moves.data() + (size_t)p * count;
        for (uint32_t i = 0; i < count; i++) if (p_weights[i] != 0.0f) out[p] += p_weights[i] * m[i];
    }
    return out;
}

void HumanShapes::move_rig(const HumanShape& p_shape, MeshRig& r_rig, Skeleton& r_skeleton) const
{
    std::unordered_map<std::string, vec3> moved;
    for (size_t j = 0; j < joints.size(); j++) {
        vec3 d(0.0f);
        for (uint32_t i = 0; i < count; i++) d += p_shape.weights[i] * joint_moves[(size_t)i * joints.size() + j];
        moved[joints[j]] = d;
    }
    for (size_t j = 0; j < r_rig.joints.size() && j < r_rig.inverse_binds.size(); j++) {
        if (const auto it = moved.find(r_rig.joints[j]); it != moved.end()) r_rig.inverse_binds[j] = r_rig.inverse_binds[j] * translate(mat4(1.0f), -it->second);
    }
    std::vector<mat4> global(r_skeleton.joint_count());
    r_skeleton.globals(r_skeleton.rest.data(), global.data());
    for (size_t j = 0; j < global.size(); j++) {
        if (const auto it = moved.find(r_skeleton.names[j]); it != moved.end()) global[j][3] += vec4(it->second, 0.0f);
        const int32_t parent = r_skeleton.parents[j];
        r_skeleton.rest[j].translation = parent == SKELETON_NO_JOINT ? vec3(global[j][3]) : vec3(inverse(global[parent]) * global[j][3]);
    }
}

void HumanShapes::morphs(const HumanShape& p_shape, std::vector<float>& r_weights) const
{
    const size_t added = HEAD_MORPHS + count;
    if (r_weights.size() < added) return;
    const size_t first = r_weights.size() - added;
    for (size_t i = 0; i < first; i++) r_weights[i] *= 1.0f + p_shape.size;
    for (int i = 0; i < 3; i++) r_weights[first + i] = p_shape.shift[i] / HEAD_UNIT;
    r_weights[first + 3] = p_shape.size;
    std::copy(p_shape.weights.begin(), p_shape.weights.end(), r_weights.begin() + first + HEAD_MORPHS);
}

static uint64_t _cell(ivec3 p_cell)
{
    return ((uint64_t)(uint32_t)(p_cell.x & 0x1FFFFF) << 42) | ((uint64_t)(uint32_t)(p_cell.y & 0x1FFFFF) << 21) | (uint64_t)(uint32_t)(p_cell.z & 0x1FFFFF);
}

std::vector<uint32_t> HumanShapes::_match(const MeshData& p_mesh) const
{
    std::unordered_multimap<uint64_t, uint32_t> cells;
    cells.reserve(points);
    for (uint32_t p = 0; p < points; p++) cells.emplace(_cell(ivec3(glm::floor(base[p] / MATCH_CELL))), p);

    std::vector<uint32_t> out(p_mesh.vertices.size(), ON_HEAD);
    std::vector<uint8_t> found(points, 0);
    for (uint32_t v = 0; v < (uint32_t)out.size(); v++) {
        const vec3 at = mesh_position(p_mesh, v);
        const ivec3 lo(glm::floor((at - MATCH_DISTANCE) / MATCH_CELL)), hi(glm::floor((at + MATCH_DISTANCE) / MATCH_CELL));
        float best = MATCH_DISTANCE;
        for (int x = lo.x; x <= hi.x; x++) for (int y = lo.y; y <= hi.y; y++) for (int z = lo.z; z <= hi.z; z++) {
            const auto [first, last] = cells.equal_range(_cell(ivec3(x, y, z)));
            for (auto it = first; it != last; ++it) {
                const float d = distance(at, base[it->second]);
                if (d >= best) continue;
                best = d;
                out[v] = it->second;
            }
        }
        if (out[v] != ON_HEAD) found[out[v]] = 1;
    }
    const size_t missing = (size_t)std::count(found.begin(), found.end(), (uint8_t)0);
    if (missing == 0) return out;
    log_write("HumanShapes: %zu of %u body points are not in the base human.", missing, points);
    return {};
}

static std::vector<uvec3> _triangles(const MeshData& p_mesh, const std::vector<uint32_t>& p_match)
{
    std::vector<uvec3> out;
    const MeshLod& lod = p_mesh.lods.front();
    for (uint32_t p = lod.page_first; p < lod.page_first + lod.page_count; p++) {
        const MeshPage& page = p_mesh.pages[p];
        for (uint32_t ci = page.meshlet_first; ci < page.meshlet_first + page.meshlet_count; ci++) {
            const MeshMeshlet& c = p_mesh.meshlets[ci];
            for (uint32_t t = 0; t < c.tri_count; t++) {
                const uint32_t packed = p_mesh.local_tris[page.tri_first + c.tri_offset + t];
                uvec3 at;
                uint32_t free = 0;
                for (uint32_t k = 0; k < 3; k++) {
                    at[k] = page.vertex_first + c.vertex_offset + ((packed >> (8 * k)) & 0xFFu);
                    if (p_match[at[k]] != HumanShapes::ON_HEAD) free++;
                }
                if (free == 3) out.push_back(uvec3(p_match[at.x], p_match[at.y], p_match[at.z]));
            }
        }
    }
    return out;
}

static std::vector<vec3> _normals(const std::vector<uvec3>& p_triangles, const std::vector<vec3>& p_points)
{
    std::vector<vec3> out(p_points.size(), vec3(0.0f));
    for (const uvec3& t : p_triangles) {
        const vec3 n = cross(p_points[t.y] - p_points[t.x], p_points[t.z] - p_points[t.x]);
        for (int k = 0; k < 3; k++) out[t[k]] += n;
    }
    for (vec3& n : out) {
        const float l = length(n);
        n = l > 0.0f ? n / l : vec3(0.0f);
    }
    return out;
}

static bool _load_base(MeshData& r_mesh)
{
    std::string error;
    if (mesh_load(BuiltinMeshes::human_bin(), r_mesh, error) && r_mesh.skinned() && !r_mesh.lods.empty() && mesh_read_section(BuiltinMeshes::human_bin(), MeshSectionType::SKELETON, r_mesh.skeleton)) return true;
    log_write("HumanShapes: couldn't read the base human (%s).", error.c_str());
    return false;
}

bool HumanShapes::build(const HumanAsset& p_asset, const std::filesystem::path& p_bin) const
{
    MeshData mesh;
    if (!valid() || !_load_base(mesh)) return false;
    const std::vector<uint32_t> match = _match(mesh);
    if (match.empty()) return false;

    const HumanShape s = shape(p_asset);
    const std::vector<vec3> moved = _points(s.weights);
    const std::vector<uvec3> triangles = _triangles(mesh, match);
    const std::vector<vec3> before = _normals(triangles, base);
    const std::vector<vec3> after = _normals(triangles, moved);
    std::vector<vec3> positions(match.size()), normals(match.size());
    for (uint32_t v = 0; v < (uint32_t)match.size(); v++) {
        const uint32_t p = match[v];
        normals[v] = mesh_normal(mesh, v);
        positions[v] = p == ON_HEAD ? head_point(s, mesh_position(mesh, v)) : moved[p];
        if (p == ON_HEAD) continue;
        const vec3 n = normals[v] + after[p] - before[p];
        if (length(n) > 1e-3f) normals[v] = normalize(n);
    }
    mesh_reshape(mesh, positions, normals);

    if (mesh.morphs.size() >= MESH_MORPH_HEADER_WORDS) {
        MeshMorphHeader h;
        std::memcpy(&h, mesh.morphs.data(), sizeof(h));
        h.scale *= 1.0f + s.size;
        std::memcpy(mesh.morphs.data(), &h, sizeof(h));
    }
    Skeleton skeleton;
    if (skeleton.decode(mesh.skeleton) != Error::OK) return false;
    move_rig(s, mesh.rig, skeleton);
    if (skeleton.encode(mesh.skeleton) != Error::OK) return false;
    mesh.rig.skeleton = p_asset.guid;
    mesh.header.source_revision = BuiltinMeshes::HUMAN_REVISION;
    mesh.header.source_shape = hash(p_asset);
    return mesh_write(p_bin, p_asset.guid, mesh);
}

bool HumanShapes::build_preview() const
{
    MeshData mesh;
    if (!valid() || !_load_base(mesh)) return false;
    const std::vector<uint32_t> match = _match(mesh);
    if (match.empty()) return false;

    const std::vector<uvec3> triangles = _triangles(mesh, match);
    const std::vector<vec3> before = _normals(triangles, base);
    std::vector<vec3> turns(moves.size());
    std::vector<vec3> moved(points);
    for (uint32_t i = 0; i < count; i++) {
        for (uint32_t p = 0; p < points; p++) moved[p] = base[p] + moves[(size_t)p * count + i];
        const std::vector<vec3> after = _normals(triangles, moved);
        for (uint32_t p = 0; p < points; p++) turns[(size_t)p * count + i] = after[p] - before[p];
    }

    std::vector<std::string> names = { "head_x", "head_y", "head_z", "head_size" };
    for (uint32_t i = 0; i < count; i++) names.push_back("body_" + std::to_string(i));
    std::vector<MeshMorphDelta> deltas;
    for (uint32_t v = 0; v < (uint32_t)match.size(); v++) {
        if (match[v] == ON_HEAD) {
            for (uint32_t i = 0; i < 3; i++) {
                vec3 d(0.0f);
                d[i] = HEAD_UNIT;
                deltas.push_back({ v, i, d, vec3(0.0f) });
            }
            deltas.push_back({ v, 3, mesh_position(mesh, v) - pivot, vec3(0.0f) });
            continue;
        }
        const size_t first = (size_t)match[v] * count;
        for (uint32_t i = 0; i < count; i++) {
            if (length(moves[first + i]) < MORPH_MIN_MOVE && length(turns[first + i]) < MORPH_MIN_TURN) continue;
            deltas.push_back({ v, HEAD_MORPHS + i, moves[first + i], turns[first + i] });
        }
    }
    mesh_append_morphs(mesh, names, deltas);
    mesh.rig.skeleton = BuiltinMeshes::HUMAN_PREVIEW;
    if (const char* why = mesh_validate_morphs(mesh.morphs, mesh.header.vertex_count)) {
        log_write("HumanShapes: preview human: %s", why);
        return false;
    }
    return mesh_write(BuiltinMeshes::human_preview_bin(), BuiltinMeshes::HUMAN_PREVIEW, mesh);
}

}
