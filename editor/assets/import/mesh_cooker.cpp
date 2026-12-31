#include <editor/assets/import/mesh_cooker.h>
#include <Jolt/Jolt.h>
#include <Jolt/Geometry/ConvexHullBuilder.h>
#include <editor/assets/import/model_cooker.h>
#include <editor/application/editor_context.h>
#include <editor/documents/mesh/character_idle.h>
#include <core/animation/hair_sim.h>
#include <core/assets/asset_common.h>
#include <core/base/jobs.h>
#include <core/io/file_io.h>
#include <core/io/path.h>
#include <core/assets/mesh.h>
#include <core/project/project.h>
#include <assimp/config.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <meshoptimizer.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <toml++/toml.hpp>
#include <windows.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <core/io/image_io.h>
#include <cmath>
#include <mutex>
#include <queue>
#include <cstring>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>
#include <editor/assets/import/asset_import_tracker.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <drivers/toml/toml_helpers.h>
#include <assimp/postprocess.h>
#include <assimp/matrix3x3.h>
#include <glm/gtc/quaternion.hpp>
#include <utils.h>
#include <fstream>
#include <utility>
#include <core/base/error.h>
#include <cstdio>
#include <unordered_set>
#include <cctype>
#include <string_view>

namespace hh {

static constexpr float DEGENERATE_AREA = 1e-12f;
static constexpr float MIN_HULL_TOLERANCE = 1e-4f;

static bool _material_excluded(const aiMaterial* p_mat)
{
    aiString mode;
    if (p_mat->Get("$mat.gltf.alphaMode", 0, 0, mode) == AI_SUCCESS) {
        if (std::strcmp(mode.C_Str(), "MASK") == 0 || std::strcmp(mode.C_Str(), "BLEND") == 0) return true;
    }
    return p_mat->GetTextureCount(aiTextureType_OPACITY) > 0;
}

bool mesh_node_is_proxy(const char* p_name)
{
    std::string n = p_name ? p_name : "";
    for (char& c : n) c = (char)std::tolower((unsigned char)c);
    size_t end = n.size();
    while (end > 0 && std::isdigit((unsigned char)n[end - 1])) end--;
    if (end < n.size() && end > 0 && n[end - 1] == '.') n.resize(end - 1);
    static constexpr std::string_view SUFFIX = "_proxy";
    return n.size() >= SUFFIX.size() && std::string_view(n).substr(n.size() - SUFFIX.size()) == SUFFIX;
}

static void _gather(const aiScene* p_scene, const aiNode* p_node, const aiMatrix4x4& p_parent, const std::vector<bool>& p_excluded, std::vector<vec3>& r_positions, std::vector<uint32_t>& r_indices)
{
    if (mesh_node_is_proxy(p_node->mName.C_Str())) return;
    const aiMatrix4x4 world = p_parent * p_node->mTransformation;
    const bool mirrored = aiMatrix3x3(world).Determinant() < 0.0f;

    for (uint32_t i = 0; i < p_node->mNumMeshes; i++) {
        const aiMesh* mesh = p_scene->mMeshes[p_node->mMeshes[i]];
        if (mesh->mMaterialIndex < p_excluded.size() && p_excluded[mesh->mMaterialIndex]) continue;
        const uint32_t base = (uint32_t)r_positions.size();
        for (uint32_t v = 0; v < mesh->mNumVertices; v++) {
            const aiVector3D p = world * mesh->mVertices[v];
            r_positions.push_back(vec3(p.x, p.y, p.z));
        }
        for (uint32_t f = 0; f < mesh->mNumFaces; f++) {
            const aiFace& face = mesh->mFaces[f];
            if (face.mNumIndices != 3) continue;
            r_indices.push_back(base + face.mIndices[0]);
            r_indices.push_back(base + face.mIndices[mirrored ? 2 : 1]);
            r_indices.push_back(base + face.mIndices[mirrored ? 1 : 2]);
        }
    }
    for (uint32_t c = 0; c < p_node->mNumChildren; c++) _gather(p_scene, p_node->mChildren[c], world, p_excluded, r_positions, r_indices);
}

static void _apply_transform(const mat4& p_import, std::vector<vec3>& r_positions)
{
    for (vec3& p : r_positions) p = vec3(p_import * vec4(p, 1.0f));
}

static void _weld(std::vector<vec3>& r_positions, std::vector<uint32_t>& r_indices)
{
    std::vector<unsigned int> remap(r_positions.size());
    const size_t unique = meshopt_generateVertexRemap(remap.data(), r_indices.data(), r_indices.size(), r_positions.data(), r_positions.size(), sizeof(vec3));
    std::vector<vec3> welded(unique);
    meshopt_remapVertexBuffer(welded.data(), r_positions.data(), r_positions.size(), sizeof(vec3), remap.data());
    meshopt_remapIndexBuffer(r_indices.data(), r_indices.data(), r_indices.size(), remap.data());
    r_positions = std::move(welded);
}

static void _drop_degenerate(const std::vector<vec3>& p_positions, std::vector<uint32_t>& r_indices)
{
    size_t out = 0;
    for (size_t t = 0; t + 2 < r_indices.size(); t += 3) {
        const uint32_t a = r_indices[t], b = r_indices[t + 1], c = r_indices[t + 2];
        if (a == b || b == c || a == c) continue;
        const vec3 n = cross(p_positions[b] - p_positions[a], p_positions[c] - p_positions[a]);
        if (dot(n, n) <= DEGENERATE_AREA) continue;
        r_indices[out++] = a;
        r_indices[out++] = b;
        r_indices[out++] = c;
    }
    r_indices.resize(out);
}

static void _compact(std::vector<vec3>& r_positions, std::vector<uint32_t>& r_indices)
{
    std::vector<uint32_t> map(r_positions.size(), UINT32_MAX);
    std::vector<vec3> kept;
    kept.reserve(r_positions.size());
    for (uint32_t& i : r_indices) {
        if (map[i] == UINT32_MAX) {
            map[i] = (uint32_t)kept.size();
            kept.push_back(r_positions[i]);
        }
        i = map[i];
    }
    r_positions = std::move(kept);
}

static uint32_t _root(std::vector<uint32_t>& r_parent, uint32_t p_v)
{
    while (r_parent[p_v] != p_v) {
        r_parent[p_v] = r_parent[r_parent[p_v]];
        p_v = r_parent[p_v];
    }
    return p_v;
}

static void _cull_islands(const std::vector<vec3>& p_positions, std::vector<uint32_t>& r_indices, float p_min_feature)
{
    if (p_min_feature <= 0.0f || r_indices.empty()) return;
    std::vector<uint32_t> parent(p_positions.size());
    std::iota(parent.begin(), parent.end(), 0u);
    for (size_t t = 0; t + 2 < r_indices.size(); t += 3) {
        const uint32_t a = _root(parent, r_indices[t]);
        const uint32_t b = _root(parent, r_indices[t + 1]);
        const uint32_t c = _root(parent, r_indices[t + 2]);
        parent[b] = a;
        parent[_root(parent, c)] = a;
    }

    std::vector<vec3> lo(p_positions.size(), vec3(FLT_MAX)), hi(p_positions.size(), vec3(-FLT_MAX));
    for (uint32_t i : r_indices) {
        const uint32_t r = _root(parent, i);
        lo[r] = min(lo[r], p_positions[i]);
        hi[r] = max(hi[r], p_positions[i]);
    }
    auto island_size = [&](uint32_t p_root) {
        const vec3 e = hi[p_root] - lo[p_root];
        return std::max(e.x, std::max(e.y, e.z));
    };

    uint32_t largest = UINT32_MAX;
    float largest_size = -1.0f;
    for (uint32_t i : r_indices) {
        const uint32_t r = _root(parent, i);
        const float s = island_size(r);
        if (s > largest_size) {
            largest_size = s;
            largest = r;
        }
    }

    size_t out = 0;
    for (size_t t = 0; t + 2 < r_indices.size(); t += 3) {
        const uint32_t r = _root(parent, r_indices[t]);
        if (r != largest && island_size(r) < p_min_feature) continue;
        r_indices[out++] = r_indices[t];
        r_indices[out++] = r_indices[t + 1];
        r_indices[out++] = r_indices[t + 2];
    }
    r_indices.resize(out);
}

static void _simplify(std::vector<vec3>& r_positions, std::vector<uint32_t>& r_indices, float p_error)
{
    if (r_indices.empty()) return;
    std::vector<uint32_t> out(r_indices.size());
    float result_error = 0.0f;
    size_t count = r_indices.size();
    if (p_error > 0.0f) count = meshopt_simplify(out.data(), r_indices.data(), r_indices.size(), &r_positions[0].x, r_positions.size(), sizeof(vec3), 0, p_error, meshopt_SimplifyErrorAbsolute, &result_error);
    else out = r_indices;
    out.resize(count);
    if (out.size() / 3 > CollisionCooker::MAX_MESH_TRIS) {
        std::vector<uint32_t> capped(out.size());
        const size_t n = meshopt_simplify(capped.data(), out.data(), out.size(), &r_positions[0].x, r_positions.size(), sizeof(vec3), (size_t)CollisionCooker::MAX_MESH_TRIS * 3, FLT_MAX, meshopt_SimplifyErrorAbsolute, &result_error);
        if (n >= 3) {
            capped.resize(n);
            out = std::move(capped);
        }
    }
    r_indices = std::move(out);
    _drop_degenerate(r_positions, r_indices);
    _compact(r_positions, r_indices);
}

static bool _build_hull(const std::vector<vec3>& p_points, float p_tolerance, Collision& r_collision)
{
    JPH::ConvexHullBuilder::Positions points;
    points.reserve(p_points.size());
    for (const vec3& p : p_points) points.push_back(JPH::Vec3(p.x, p.y, p.z));

    JPH::ConvexHullBuilder builder(points);
    const char* error = nullptr;
    const JPH::ConvexHullBuilder::EResult result = builder.Initialize(CollisionCooker::MAX_HULL_VERTICES, std::max(p_tolerance, MIN_HULL_TOLERANCE), error);
    if (result != JPH::ConvexHullBuilder::EResult::Success && result != JPH::ConvexHullBuilder::EResult::MaxVerticesReached) {
        log_write("CollisionCooker: convex hull failed (%s).", error ? error : "unknown");
        return false;
    }

    std::vector<uint32_t> map(p_points.size(), UINT32_MAX);
    auto vertex = [&](int p_index) {
        if (map[p_index] == UINT32_MAX) {
            map[p_index] = (uint32_t)r_collision.vertices.size();
            r_collision.vertices.push_back(p_points[p_index]);
        }
        return map[p_index];
    };
    for (const JPH::ConvexHullBuilder::Face* face : builder.GetFaces()) {
        if (face->mRemoved || !face->mFirstEdge) continue;
        std::vector<int> loop;
        const JPH::ConvexHullBuilder::Edge* e = face->mFirstEdge;
        do {
            loop.push_back(e->mStartIdx);
            e = e->mNextEdge;
        } while (e && e != face->mFirstEdge);
        for (size_t i = 1; i + 1 < loop.size(); i++) {
            r_collision.indices.push_back(vertex(loop[0]));
            r_collision.indices.push_back(vertex(loop[i]));
            r_collision.indices.push_back(vertex(loop[i + 1]));
        }
    }
    return !r_collision.indices.empty();
}

static void _fit_primitive(const std::vector<vec3>& p_points, CollisionType p_type, Collision& r_collision)
{
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (const vec3& p : p_points) {
        lo = min(lo, p);
        hi = max(hi, p);
    }
    const vec3 center = (lo + hi) * 0.5f;
    const vec3 half = max((hi - lo) * 0.5f, vec3(CollisionCooker::MIN_PRIMITIVE_SIZE));
    r_collision.center = center;
    r_collision.half_extents = half;

    if (p_type == CollisionType::SPHERE) {
        float r2 = 0.0f;
        for (const vec3& p : p_points) r2 = std::max(r2, dot(p - center, p - center));
        r_collision.radius = std::max(std::sqrt(r2), CollisionCooker::MIN_PRIMITIVE_SIZE);
        return;
    }
    if (p_type != CollisionType::CAPSULE) return;

    const int axis = half.x >= half.y && half.x >= half.z ? 0 : (half.z >= half.y ? 2 : 1);
    vec3 dir(0.0f);
    dir[axis] = 1.0f;
    if (axis == 0) r_collision.rotation = angleAxis(-half_pi<float>(), vec3(0.0f, 0.0f, 1.0f));
    else if (axis == 2) r_collision.rotation = angleAxis(half_pi<float>(), vec3(1.0f, 0.0f, 0.0f));

    float r2 = 0.0f;
    for (const vec3& p : p_points) {
        const vec3 d = p - center;
        const vec3 perp = d - dir * dot(d, dir);
        r2 = std::max(r2, dot(perp, perp));
    }
    r_collision.radius = std::max(std::sqrt(r2), CollisionCooker::MIN_PRIMITIVE_SIZE);
    r_collision.half_height = std::max(half[axis] - r_collision.radius, CollisionCooker::MIN_PRIMITIVE_SIZE);
}

static constexpr float RAD_PER_DEG = 0.017453292519943295f;
static constexpr float DEG_PER_RAD = 57.29577951308232f;

CollisionShape collision_shape_cook(const CollisionShapeSettings& p_shape)
{
    CollisionShape s;
    s.type = (uint32_t)p_shape.type;
    s.center = vec4(p_shape.position, 0.0f);
    const quat q = normalize(quat(p_shape.rotation * RAD_PER_DEG));
    s.rotation = vec4(q.x, q.y, q.z, q.w);
    s.half_extents = vec4(max(p_shape.half_extents, vec3(CollisionCooker::MIN_PRIMITIVE_SIZE)), 0.0f);
    s.radius = std::max(p_shape.radius, CollisionCooker::MIN_PRIMITIVE_SIZE);
    s.half_height = std::max(p_shape.half_height, CollisionCooker::MIN_PRIMITIVE_SIZE);
    s.top_radius = std::max(p_shape.top_radius, CollisionCooker::MIN_PRIMITIVE_SIZE);
    return s;
}

CollisionShapeSettings collision_shape_from(const Collision& p_collision)
{
    CollisionShapeSettings s;
    s.name = collision_type_label(p_collision.type);
    s.type = p_collision.type;
    s.position = p_collision.center;
    s.rotation = eulerAngles(p_collision.rotation) * DEG_PER_RAD;
    s.half_extents = p_collision.half_extents;
    s.radius = p_collision.radius;
    s.half_height = p_collision.half_height;
    return s;
}

static vec3 _read_vec3_const(const toml::node_view<const toml::node> p_node, vec3 p_fallback)
{
    const toml::array* a = p_node.as_array();
    if (!a || a->size() != 3) return p_fallback;
    return vec3((float)(*a)[0].value_or((double)p_fallback.x), (float)(*a)[1].value_or((double)p_fallback.y), (float)(*a)[2].value_or((double)p_fallback.z));
}

static toml::array _vec3(vec3 p_v)
{
    return toml::array{ (double)p_v.x, (double)p_v.y, (double)p_v.z };
}

CollisionShapeSettings collision_generated_shape(CollisionType p_type, int32_t p_slot)
{
    CollisionShapeSettings s;
    s.type = p_type;
    s.slot = p_slot;
    s.name = collision_type_label(p_type);
    return s;
}

bool collision_settings_empty(const CollisionSettings& p_settings)
{
    return p_settings.type == CollisionType::NONE || (p_settings.type == CollisionType::SHAPES && p_settings.shapes.empty());
}

bool collision_settings_generated(const CollisionSettings& p_settings)
{
    if (p_settings.type != CollisionType::SHAPES) return false;
    return std::any_of(p_settings.shapes.begin(), p_settings.shapes.end(), [](const CollisionShapeSettings& s) { return s.generated(); });
}

void collision_settings_read(const toml::table& p_import, CollisionSettings& r_settings)
{
    const toml::node_view<const toml::node> rec(p_import);
    r_settings.type = collision_type_from_name(rec["collision_type"].value_or(std::string()), r_settings.type);
    r_settings.error = (float)rec["collision_error"].value_or((double)r_settings.error);
    r_settings.min_feature = (float)rec["collision_min_feature"].value_or((double)r_settings.min_feature);
    r_settings.exclude_masked = rec["collision_exclude_masked"].value_or(r_settings.exclude_masked);
    r_settings.shapes.clear();
    const toml::array* shapes = rec["collision_shapes"].as_array();
    if (!shapes) return;
    for (const toml::node& n : *shapes) {
        const toml::table* t = n.as_table();
        if (!t) continue;
        const toml::node_view<const toml::node> v(*t);
        CollisionShapeSettings s;
        s.name = v["name"].value_or(std::string());
        s.type = collision_type_from_name(v["type"].value_or(std::string()), CollisionType::BOX);
        if (!collision_type_shape(s.type) && !s.generated()) s.type = CollisionType::BOX;
        s.position = _read_vec3_const(v["position"], s.position);
        s.rotation = _read_vec3_const(v["rotation"], s.rotation);
        s.half_extents = _read_vec3_const(v["half_extents"], s.half_extents);
        s.radius = (float)v["radius"].value_or((double)s.radius);
        s.half_height = (float)v["half_height"].value_or((double)s.half_height);
        s.top_radius = (float)v["top_radius"].value_or((double)s.top_radius);
        s.slot = (int32_t)v["slot"].value_or((int64_t)s.slot);
        s.error = (float)v["error"].value_or((double)s.error);
        s.min_feature = (float)v["min_feature"].value_or((double)s.min_feature);
        s.exclude_masked = v["exclude_masked"].value_or(s.exclude_masked);
        r_settings.shapes.push_back(std::move(s));
    }
}

void collision_settings_write(toml::table& r_import, const CollisionSettings& p_settings)
{
    r_import.insert_or_assign("collision_type", collision_type_name(p_settings.type));
    r_import.insert_or_assign("collision_error", static_cast<double>(p_settings.error));
    r_import.insert_or_assign("collision_min_feature", static_cast<double>(p_settings.min_feature));
    r_import.insert_or_assign("collision_exclude_masked", p_settings.exclude_masked);
    if (p_settings.shapes.empty()) {
        r_import.erase("collision_shapes");
        return;
    }
    toml::array shapes;
    for (const CollisionShapeSettings& s : p_settings.shapes) {
        shapes.push_back(toml::table{
            { "name", s.name },
            { "type", collision_type_name(s.type) },
            { "position", _vec3(s.position) },
            { "rotation", _vec3(s.rotation) },
            { "half_extents", _vec3(s.half_extents) },
            { "radius", static_cast<double>(s.radius) },
            { "half_height", static_cast<double>(s.half_height) },
            { "top_radius", static_cast<double>(s.top_radius) },
            { "slot", static_cast<int64_t>(s.slot) },
            { "error", static_cast<double>(s.error) },
            { "min_feature", static_cast<double>(s.min_feature) },
            { "exclude_masked", s.exclude_masked } });
    }
    r_import.insert_or_assign("collision_shapes", std::move(shapes));
}

static bool _generate_part(const aiScene* p_scene, const CollisionShapeSettings& p_shape, const mat4& p_import, Collision& r_collision)
{
    const std::vector<uint32_t> materials = MeshCooker::material_slots(p_scene);
    std::vector<bool> excluded(p_scene->mNumMaterials, false);
    for (uint32_t m = 0; m < p_scene->mNumMaterials; m++) {
        if (p_shape.exclude_masked) excluded[m] = _material_excluded(p_scene->mMaterials[m]);
        if (p_shape.slot >= 0 && ((size_t)p_shape.slot >= materials.size() || m != materials[p_shape.slot])) excluded[m] = true;
    }

    std::vector<vec3> positions;
    std::vector<uint32_t> indices;
    _gather(p_scene, p_scene->mRootNode, aiMatrix4x4(), excluded, positions, indices);
    r_collision.source_triangles += (uint32_t)(indices.size() / 3);
    _apply_transform(p_import, positions);
    _weld(positions, indices);
    _drop_degenerate(positions, indices);
    _cull_islands(positions, indices, p_shape.min_feature);
    _compact(positions, indices);
    if (indices.empty()) {
        log_write("CollisionCooker: '%s' has no triangles to build from (wrong slot, or all of it is masked).", p_shape.name.c_str());
        return false;
    }

    CollisionPart part;
    part.type = (uint32_t)p_shape.type;
    part.vertex_first = (uint32_t)r_collision.vertices.size();
    part.index_first = (uint32_t)r_collision.indices.size();
    if (p_shape.type == CollisionType::MESH) {
        _simplify(positions, indices, p_shape.error);
        r_collision.vertices.insert(r_collision.vertices.end(), positions.begin(), positions.end());
        for (uint32_t i : indices) r_collision.indices.push_back(part.vertex_first + i);
    } else if (!_build_hull(positions, p_shape.error, r_collision)) {
        r_collision.vertices.resize(part.vertex_first);
        r_collision.indices.resize(part.index_first);
        return false;
    }
    part.vertex_count = (uint32_t)r_collision.vertices.size() - part.vertex_first;
    part.index_count = (uint32_t)r_collision.indices.size() - part.index_first;
    r_collision.parts.push_back(part);
    return true;
}

static bool _build_shape_list(const aiScene* p_scene, const CollisionSettings& p_settings, const mat4& p_import, Collision& r_collision)
{
    r_collision = Collision{};
    r_collision.type = CollisionType::SHAPES;
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (const CollisionShapeSettings& s : p_settings.shapes) {
        if (s.generated()) {
            if (p_scene && p_scene->mRootNode) _generate_part(p_scene, s, p_import, r_collision);
            continue;
        }
        const CollisionShape shape = collision_shape_cook(s);
        r_collision.shapes.push_back(shape);
        const vec3 reach(std::max({ length(vec3(shape.half_extents)), shape.radius + shape.half_height, shape.top_radius + shape.half_height }));
        lo = min(lo, s.position - reach);
        hi = max(hi, s.position + reach);
    }
    for (const vec3& p : r_collision.vertices) {
        lo = min(lo, p);
        hi = max(hi, p);
    }
    if (r_collision.shapes.empty() && r_collision.parts.empty()) return false;
    r_collision.bounds_min = lo;
    r_collision.bounds_max = hi;
    return true;
}

static bool _build_shapes(const CollisionSettings& p_settings, Collision& r_collision)
{
    return _build_shape_list(nullptr, p_settings, mat4(1.0f), r_collision);
}

bool CollisionCooker::build(const aiScene* p_scene, const CollisionSettings& p_settings, const mat4& p_import, Collision& r_collision)
{
    if (p_settings.type == CollisionType::SHAPES) return _build_shape_list(p_scene, p_settings, p_import, r_collision);
    r_collision = Collision{};
    r_collision.type = p_settings.type;
    if (p_settings.type == CollisionType::NONE) return true;
    if (!p_scene || !p_scene->mRootNode) return false;

    std::vector<bool> excluded(p_scene->mNumMaterials, false);
    if (p_settings.exclude_masked) {
        for (uint32_t m = 0; m < p_scene->mNumMaterials; m++) excluded[m] = _material_excluded(p_scene->mMaterials[m]);
    }

    std::vector<vec3> positions;
    std::vector<uint32_t> indices;
    _gather(p_scene, p_scene->mRootNode, aiMatrix4x4(), excluded, positions, indices);
    r_collision.source_triangles = (uint32_t)(indices.size() / 3);
    if (indices.empty()) {
        log_write("CollisionCooker: no triangles left to build collision from (all materials excluded?).");
        return false;
    }

    _apply_transform(p_import, positions);
    _weld(positions, indices);
    _drop_degenerate(positions, indices);
    _cull_islands(positions, indices, p_settings.min_feature);
    _compact(positions, indices);
    if (indices.empty()) return false;

    switch (p_settings.type) {
        case CollisionType::MESH:
            _simplify(positions, indices, p_settings.error);
            r_collision.vertices = std::move(positions);
            r_collision.indices = std::move(indices);
            break;
        case CollisionType::HULL:
            if (!_build_hull(positions, p_settings.error, r_collision)) return false;
            break;
        default:
            _fit_primitive(positions, p_settings.type, r_collision);
            break;
    }

    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    if (r_collision.primitive()) {
        lo = r_collision.center - r_collision.half_extents;
        hi = r_collision.center + r_collision.half_extents;
    } else {
        for (const vec3& p : r_collision.vertices) {
            lo = min(lo, p);
            hi = max(hi, p);
        }
    }
    r_collision.bounds_min = lo;
    r_collision.bounds_max = hi;
    return r_collision.primitive() || !r_collision.indices.empty();
}

bool CollisionCooker::has_collision(const std::filesystem::path& p_mesh_asset)
{
    toml::table tbl;
    try { tbl = toml::parse_file(p_mesh_asset.string()); }
    catch (const toml::parse_error&) { return false; }
    return tbl[asset_type_section(AssetType::MESH)]["collision"].value_or(false);
}

struct CollisionReimport
{
    std::filesystem::path mesh_asset;
    std::filesystem::path source;
    std::filesystem::path staged_record;
    std::filesystem::path mesh_bin;
    std::filesystem::path staged_bin;
    Guid mesh;
    MeshCooker::CookSettings settings;
};

static Error _write_record(const CollisionReimport& p_job, const std::filesystem::path& p_out)
{
    toml::table tbl;
    try { tbl = toml::parse_file(p_job.mesh_asset.string()); }
    catch (const toml::parse_error&) { return Error::FAILED; }
    if (toml::table* rec = tbl["import"].as_table()) {
        rec->erase("generate_collision");
        collision_settings_write(*rec, p_job.settings.collision);
    }
    if (toml::table* mesh = tbl[asset_type_section(AssetType::MESH)].as_table()) mesh->insert_or_assign("collision", !collision_settings_empty(p_job.settings.collision));
    std::ostringstream ss;
    ss << tbl;
    return write_file_atomic(p_out, ss.str()) ? Error::OK : Error::FAILED;
}

static Error _reimport_collision(const CollisionReimport& p_job, ImportStep p_step)
{
    using enum Error;
    Assimp::Importer importer;
    importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
    const CollisionSettings& settings = p_job.settings.collision;
    const bool none = collision_settings_empty(settings);
    const bool needs_scene = !none && (settings.type != CollisionType::SHAPES || collision_settings_generated(settings));
    const aiScene* scene = needs_scene ? importer.ReadFile(p_job.source.string(), MeshCooker::import_flags()) : nullptr;
    if (p_step.cancelled()) return CANCELED;
    if (!scene && needs_scene) {
        log_write("CollisionCooker: assimp failed for %s (%s)", p_job.source.string().c_str(), importer.GetErrorString());
        return FAILED;
    }
    if (scene) ModelCooker::fbx_to_meters(scene);
    p_step.report(0.5f);

    Collision collision;
    if (!none && !CollisionCooker::build(scene, settings, MeshCooker::import_matrix(p_job.settings), collision)) return FAILED;
    if (p_step.cancelled()) return CANCELED;
    if (mesh_write_collision(p_job.mesh_bin, p_job.staged_bin, none ? std::vector<uint8_t>() : collision.to_payload()) != MeshCollisionWrite::OK) {
        log_write("CollisionCooker: couldn't write collision into '%s'.", p_job.mesh_bin.string().c_str());
        return FAILED;
    }

    if (_write_record(p_job, p_job.staged_record) != OK) return FAILED;
    p_step.report(1.0f);
    return OK;
}

Error CollisionCooker::write_shapes(EditorContext& ctx, const std::filesystem::path& p_mesh_asset, const CollisionSettings& p_settings)
{
    using enum Error;
    const AssetInfo info = read_asset_info(p_mesh_asset);
    if (!info.valid() || info.type != AssetType::MESH || !ctx.project) return FAILED;
    CollisionReimport job;
    std::filesystem::path source;
    MeshCooker::load_settings(p_mesh_asset, job.settings, source);
    job.settings.collision = p_settings;
    job.settings.collision.type = CollisionType::SHAPES;
    job.mesh_asset = p_mesh_asset;
    job.mesh = info.guid;
    job.mesh_bin = ctx.project->content_path(info.guid);
    if (!mesh_has_collision_slot(job.mesh_bin) || collision_settings_generated(job.settings.collision)) return reimport(ctx, p_mesh_asset, job.settings.collision);

    Collision collision;
    const bool none = !_build_shapes(job.settings.collision, collision);
    if (mesh_write_collision(job.mesh_bin, job.mesh_bin, none ? std::vector<uint8_t>() : collision.to_payload()) != MeshCollisionWrite::OK) {
        log_write("CollisionCooker: couldn't write collision into '%s'.", job.mesh_bin.string().c_str());
        return FAILED;
    }
    return _write_record(job, p_mesh_asset);
}

Error CollisionCooker::reimport(EditorContext& ctx, const std::filesystem::path& p_mesh_asset, const CollisionSettings& p_settings)
{
    using enum Error;
    const AssetInfo info = read_asset_info(p_mesh_asset);
    if (!info.valid() || info.type != AssetType::MESH) return FAILED;

    CollisionReimport job;
    if (!MeshCooker::load_settings(p_mesh_asset, job.settings, job.source)) {
        log_write("Collision failed: '%s' has no import source.", p_mesh_asset.filename().string().c_str());
        return FAILED;
    }
    std::error_code ec;
    if (!std::filesystem::exists(job.source, ec)) {
        log_write("Collision failed: source '%s' no longer exists.", job.source.string().c_str());
        return FAILED;
    }
    job.settings.collision = p_settings;
    job.mesh_asset = p_mesh_asset;
    job.mesh = info.guid;
    job.mesh_bin = ctx.project->content_path(info.guid);

    if (!mesh_has_collision_slot(job.mesh_bin)) {
        ModelCooker::Settings settings;
        settings.mesh_settings = job.settings;
        log_write("'%s' was cooked before collision lived in the mesh file, reimporting the mesh to add it.", p_mesh_asset.filename().string().c_str());
        return ModelCooker::reimport(ctx, p_mesh_asset, &settings);
    }

    std::shared_ptr<ImportSession> session = ctx.imports->begin(*ctx.project, p_mesh_asset);
    if (!session) return FAILED;
    const ImportSession::Staged staged = session->stage(*ctx.project, p_mesh_asset, info.guid, true, true);
    session->keep_loaded(p_mesh_asset);
    job.staged_record = staged.asset;
    job.staged_bin = staged.content_bin;
    job_system().run_background_owned([job, session]{
        session->finish(_reimport_collision(job, session->step()));
    }, nullptr, "Collision Cook");
    log_write("Building collision for '%s'.", p_mesh_asset.filename().string().c_str());
    return OK;
}

namespace {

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

static constexpr float SHARE_SIMPLIFY = 0.1f;
static constexpr float SHARE_RASTER = 0.75f;
static constexpr float SHARE_SWEEP = 0.95f;

vec3 _closest(const vec3& p, const vec3& a, const vec3& b, const vec3& c)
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

void _report(const ImportStep* p_step, float p_t)
{
    if (p_step) p_step->report(p_t);
}

bool _cancelled(const ImportStep* p_step)
{
    return p_step && p_step->cancelled();
}

}

float SdfCooker::voxel_size(vec3 p_extent)
{
    return std::clamp(std::max(p_extent.x, std::max(p_extent.y, p_extent.z)) / VOXELS_PER_AXIS, VOXEL_MIN, VOXEL_MAX);
}

std::vector<uint32_t> SdfCooker::bake(const std::vector<vec3>& p_positions, const std::vector<uint32_t>& p_vertex_slots, const std::vector<uint32_t>& p_indices, const ImportStep* p_step, Stats& r_stats)
{
    r_stats = {};
    const size_t index_count = p_indices.size() - p_indices.size() % 3;
    if (index_count == 0 || p_positions.empty()) return {};

    std::vector<SdfVertexKey> keys(p_positions.size());
    for (size_t v = 0; v < p_positions.size(); v++) keys[v] = { p_positions[v], v < p_vertex_slots.size() ? std::min<uint32_t>(p_vertex_slots[v], MESH_SDF_DISTANCE_MASK) : 0u };
    std::vector<uint32_t> remap(p_positions.size());
    const size_t unique = meshopt_generateVertexRemap(remap.data(), p_indices.data(), index_count, keys.data(), keys.size(), sizeof(SdfVertexKey));
    std::vector<SdfVertexKey> welded(unique);
    meshopt_remapVertexBuffer(welded.data(), keys.data(), keys.size(), sizeof(SdfVertexKey), remap.data());
    std::vector<vec3> positions(unique);
    for (size_t v = 0; v < unique; v++) positions[v] = welded[v].position;
    std::vector<uint32_t> indices(index_count);
    meshopt_remapIndexBuffer(indices.data(), p_indices.data(), index_count, remap.data());

    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (uint32_t i : indices) {
        lo = glm::min(lo, positions[i]);
        hi = glm::max(hi, positions[i]);
    }
    const vec3 extent = glm::max(hi - lo, vec3(0.0f));

    float voxel = voxel_size(extent);
    uvec3 dims(2u);
    for (uint32_t guard = 0; guard < 512; guard++) {
        const vec3 span = extent + vec3(2.0f * PAD_VOXELS * voxel);
        dims = uvec3(glm::max(glm::ceil(span / voxel), vec3(1.0f))) + 1u;
        const uint64_t total = (uint64_t)dims.x * dims.y * dims.z;
        const uint32_t widest = std::max(dims.x, std::max(dims.y, dims.z));
        if (total <= MAX_SAMPLES && widest <= MAX_AXIS) break;
        const float ratio = std::max(std::cbrt((float)total / (float)MAX_SAMPLES), (float)widest / (float)MAX_AXIS);
        voxel *= std::max(VOXEL_GROWTH, ratio);
    }
    const vec3 origin = (lo + hi) * 0.5f - vec3(dims - 1u) * voxel * 0.5f;

    std::vector<uint32_t> source(index_count);
    size_t n = meshopt_simplify(source.data(), indices.data(), index_count, &positions[0].x, unique, sizeof(vec3), 0, voxel * SOURCE_ERROR_VOXELS, meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune, nullptr);
    if (n / 3 > SOURCE_MAX_TRIS) n = meshopt_simplifySloppy(source.data(), indices.data(), index_count, &positions[0].x, unique, sizeof(vec3), nullptr, (size_t)SOURCE_MAX_TRIS * 3, FLT_MAX, nullptr);
    if (n < 3) {
        if (index_count / 3 > SOURCE_MAX_TRIS) return {};
        source = indices;
        n = index_count;
    }
    source.resize(n);
    _report(p_step, SHARE_SIMPLIFY);
    if (_cancelled(p_step)) return {};

    const float seed = SEED_VOXELS * voxel;
    const ivec3 last = ivec3(dims) - 1;
    std::vector<SdfTri> tris;
    tris.reserve(n / 3);
    for (size_t t = 0; t + 2 < n; t += 3) {
        SdfTri tri{};
        tri.a = positions[source[t]];
        tri.b = positions[source[t + 1]];
        tri.c = positions[source[t + 2]];
        tri.n = cross(tri.b - tri.a, tri.c - tri.a);
        if (dot(tri.n, tri.n) < 1e-24f) continue;
        const vec3 tmin = glm::min(tri.a, glm::min(tri.b, tri.c));
        const vec3 tmax = glm::max(tri.a, glm::max(tri.b, tri.c));
        tri.lo = glm::clamp(ivec3(glm::floor((tmin - origin - seed) / voxel)), ivec3(0), last);
        tri.hi = glm::clamp(ivec3(glm::ceil((tmax - origin + seed) / voxel)), ivec3(0), last);
        tri.slot = welded[source[t]].slot;
        tris.push_back(tri);
    }
    if (tris.empty()) return {};
    r_stats.source_tris = (uint32_t)tris.size();

    const size_t sx = dims.x;
    const size_t sxy = (size_t)dims.x * dims.y;
    const size_t total = sxy * dims.z;
    std::vector<float> dist2(total, FLT_MAX);
    std::vector<vec3> closest(total, vec3(0.0f));
    std::vector<uint16_t> slots(total, 0u);
    std::vector<uint32_t> tri_of(total, 0u);
    std::vector<int8_t> face_sign(total, 1);
    auto sample_pos = [&](size_t p_x, size_t p_y, size_t p_z) { return origin + vec3((float)p_x, (float)p_y, (float)p_z) * voxel; };

    const uint32_t thread_count = std::clamp<uint32_t>(std::thread::hardware_concurrency(), 1u, std::min<uint32_t>(MAX_THREADS, dims.z));
    std::atomic<uint64_t> done{ 0 };
    std::atomic<bool> abort{ false };
    const float seed2 = seed * seed;
    auto raster = [&](int32_t p_z0, int32_t p_z1) {
        uint32_t pending = 0;
        for (uint32_t ti = 0; ti < (uint32_t)tris.size(); ti++) {
            const SdfTri& tri = tris[ti];
            if (++pending == PROGRESS_TRIS) {
                done.fetch_add(pending, std::memory_order_relaxed);
                pending = 0;
                if (abort.load(std::memory_order_relaxed)) return;
            }
            const int32_t z_lo = std::max(tri.lo.z, p_z0);
            const int32_t z_hi = std::min(tri.hi.z, p_z1 - 1);
            for (int32_t z = z_lo; z <= z_hi; z++) {
                for (int32_t y = tri.lo.y; y <= tri.hi.y; y++) {
                    for (int32_t x = tri.lo.x; x <= tri.hi.x; x++) {
                        const vec3 p = sample_pos(x, y, z);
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
        const uint64_t work = (uint64_t)tris.size() * workers.size();
        while (done.load(std::memory_order_relaxed) < work) {
            if (_cancelled(p_step)) {
                abort.store(true);
                break;
            }
            _report(p_step, SHARE_SIMPLIFY + (SHARE_RASTER - SHARE_SIMPLIFY) * (float)done.load(std::memory_order_relaxed) / (float)std::max<uint64_t>(work, 1));
            std::this_thread::sleep_for(std::chrono::milliseconds(PROGRESS_POLL_MS));
        }
        for (std::thread& t : workers) t.join();
        if (abort.load()) return {};
    }
    _report(p_step, SHARE_RASTER);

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
        const vec3 p = sample_pos(x, y, z);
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
    const uint32_t sweeps = SWEEP_ROUNDS * 2;
    for (uint32_t s = 0; s < sweeps; s++) {
        if (_cancelled(p_step)) return {};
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
    std::vector<vec3>().swap(closest);
    std::vector<uint32_t>().swap(tri_of);

    std::vector<float> dist(total);
    for (size_t i = 0; i < total; i++) dist[i] = dist2[i] == FLT_MAX ? FLT_MAX : std::sqrt(dist2[i]);
    std::vector<float>().swap(dist2);

    constexpr uint8_t UNKNOWN = 0, BLOCKER = 1, OUTSIDE = 2;
    const float block = voxel * 0.8660254f;
    std::vector<uint8_t> state(total, UNKNOWN);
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
    std::vector<uint32_t>().swap(stack);

    const float unit = voxel / UNITS_PER_VOXEL;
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
    _report(p_step, 1.0f);

    r_stats.voxel = voxel;
    r_stats.dims = dims;
    r_stats.words = (uint32_t)words.size();
    return words;
}

using namespace glm;

struct GatheredMesh
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<uint32_t> tri_slots;
    uint32_t slot_count = 0;
    std::vector<uint8_t> hair_slots;
    std::vector<MeshCooker::HairMask> hair_masks;
    std::vector<uint8_t> tri_groups;
    std::vector<uint32_t> vertex_slots;
    std::vector<SkinVertex> skin_vertices;
    std::vector<std::string> joints;
    std::vector<mat4> inverse_binds;
    std::vector<std::string> morph_names;
    std::vector<MeshMorphDelta> morphs;
    std::vector<Meshlet> meshlets;
    std::vector<MeshSourceLod> lods;
    vec3 pos_min, pos_extent;
    vec2 uv_min, uv_extent;
    vec4 bounds_sphere;
};

struct SrcVert { vec3 p; vec3 n; vec2 uv; };

static i16vec2 _oct_encode(vec3 n)
{
    const float s = abs(n.x) + abs(n.y) + abs(n.z);
    if (s > 0.0f) n /= s;
    vec2 e = vec2(n.x, n.y);
    if (n.z < 0.0f) e = (1.0f - abs(vec2(e.y, e.x))) * vec2(e.x >= 0.0f ? 1.0f : -1.0f, e.y >= 0.0f ? 1.0f : -1.0f);
    e = clamp(e, -1.0f, 1.0f);
    return i16vec2((int16_t)glm::round(e.x * 32767.0f), (int16_t)glm::round(e.y * 32767.0f));
}

static const SkinVertex SKIN_RIGID = { u8vec4(0), u8vec4(255, 0, 0, 0) };
static constexpr float SKIN_WEIGHT_TRIM = 0.05f;

static constexpr float MORPH_POSITION_TRIM = 5e-4f;
static constexpr float MORPH_NORMAL_TRIM = 0.01f;

static void _gather_morphs(const aiMesh* p_mesh, const aiMatrix3x3& p_lin, const aiMatrix3x3& p_normal, uint32_t p_base, GatheredMesh& r_src)
{
    for (uint32_t a = 0; a < p_mesh->mNumAnimMeshes; a++) {
        const aiAnimMesh* shape = p_mesh->mAnimMeshes[a];
        if (!shape || !shape->HasPositions() || shape->mNumVertices != p_mesh->mNumVertices) continue;
        const std::string name = shape->mName.length ? std::string(shape->mName.C_Str()) : "morph" + std::to_string(a);
        const uint32_t morph = (uint32_t)(std::find(r_src.morph_names.begin(), r_src.morph_names.end(), name) - r_src.morph_names.begin());
        if (morph == r_src.morph_names.size()) r_src.morph_names.push_back(name);

        const bool normals = shape->HasNormals() && p_mesh->HasNormals();
        float reach = 0.0f;
        for (uint32_t v = 0; v < shape->mNumVertices; v++) reach = std::max(reach, (float)(shape->mVertices[v] - p_mesh->mVertices[v]).Length());
        for (uint32_t v = 0; v < shape->mNumVertices; v++) {
            const aiVector3D local = shape->mVertices[v] - p_mesh->mVertices[v];
            const aiVector3D p = p_lin * local;
            vec3 dn(0.0f);
            if (normals) {
                const aiVector3D rest = p_normal * p_mesh->mNormals[v];
                const aiVector3D n = p_normal * (shape->mNormals[v] - p_mesh->mNormals[v]);
                dn = vec3(n.x, n.y, n.z) / std::max((float)rest.Length(), 1e-6f);
            }
            if ((float)local.Length() <= reach * MORPH_POSITION_TRIM && length(dn) <= MORPH_NORMAL_TRIM) continue;
            r_src.morphs.push_back({ p_base + v, morph, vec3(p.x, p.y, p.z), dn });
        }
    }
}

static mat4 _to_glm(const aiMatrix4x4& m)
{
    return mat4(m.a1, m.b1, m.c1, m.d1, m.a2, m.b2, m.c2, m.d2, m.a3, m.b3, m.c3, m.d3, m.a4, m.b4, m.c4, m.d4);
}

void _gather_node(const aiScene* p_scene, const aiNode* p_node, const aiMatrix4x4& p_parent, const std::vector<uint32_t>& p_slot_of, std::vector<SrcVert>& r_verts, std::vector<uint32_t>& r_render, std::vector<SkinVertex>& r_skin, std::vector<uint32_t>& r_vert_slots, std::vector<uint32_t>& r_proxy, bool p_in_proxy, GatheredMesh& r_src)
{
    const aiMatrix4x4 world = p_parent * p_node->mTransformation;
    const bool in_proxy = p_in_proxy || mesh_node_is_proxy(p_node->mName.C_Str());
    std::vector<uint32_t>& r_indices = in_proxy ? r_proxy : r_render;

    const aiMatrix3x3 lin(world);
    const float det = lin.Determinant();
    aiMatrix3x3 nrm_mtx = lin;
    if (std::abs(det) > 1e-12f) nrm_mtx.Inverse().Transpose();
    const bool mirrored = det < 0.0f;

    for (uint32_t i = 0; i < p_node->mNumMeshes; i++) {
        const aiMesh* mesh = p_scene->mMeshes[p_node->mMeshes[i]];
        const uint32_t base = (uint32_t)r_verts.size();

        for (uint32_t vi = 0; vi < mesh->mNumVertices; vi++) {
            const aiVector3D p = world * mesh->mVertices[vi];
            const aiVector3D n = mesh->HasNormals() ? (nrm_mtx * mesh->mNormals[vi]) : aiVector3D(0.0f, 0.0f, 1.0f);
            SrcVert v{};
            v.p = vec3(p.x, p.y, p.z);
            v.n = vec3(n.x, n.y, n.z);
            v.uv = mesh->HasTextureCoords(0) ? vec2(mesh->mTextureCoords[0][vi].x, mesh->mTextureCoords[0][vi].y) : vec2(0.0f);
            r_verts.push_back(v);
        }
        const uint32_t slot = mesh->mMaterialIndex < p_slot_of.size() ? p_slot_of[mesh->mMaterialIndex] : 0u;
        r_vert_slots.resize(r_verts.size(), slot);
        _gather_morphs(mesh, lin, nrm_mtx, base, r_src);

        const bool mesh_skinned = mesh->mNumBones > 0;
        if (mesh_skinned || !r_skin.empty()) r_skin.resize(r_verts.size(), SKIN_RIGID);

        if (mesh_skinned) {
            std::vector<vec4>  acc_w(mesh->mNumVertices, vec4(0.0f));
            std::vector<uvec4> acc_j(mesh->mNumVertices, uvec4(0u));
            std::vector<int>   cnt(mesh->mNumVertices, 0);

            for (uint32_t b = 0; b < mesh->mNumBones; b++) {
                const aiBone* bone = mesh->mBones[b];
                const std::string name = bone->mName.C_Str();
                const uint32_t joint = (uint32_t)(std::find(r_src.joints.begin(), r_src.joints.end(), name) - r_src.joints.begin());
                if (joint == r_src.joints.size()) {
                    r_src.joints.push_back(name);
                    r_src.inverse_binds.push_back(_to_glm(bone->mOffsetMatrix) * inverse(_to_glm(world)));
                }
                for (uint32_t w = 0; w < bone->mNumWeights; w++) {
                    const uint32_t vid = bone->mWeights[w].mVertexId;
                    const float weight = bone->mWeights[w].mWeight;
                    if (cnt[vid] < 4) {
                        const int s = cnt[vid]++;
                        acc_j[vid][s] = joint;
                        acc_w[vid][s] = weight;
                    } else {
                        int mn = 0; for (int k = 1; k < 4; k++) if (acc_w[vid][k] < acc_w[vid][mn]) mn = k;
                        if (weight > acc_w[vid][mn]) { acc_w[vid][mn] = weight; acc_j[vid][mn] = joint; }
                    }
                }
            }

            for (uint32_t vi = 0; vi < mesh->mNumVertices; vi++) {
                vec4 wv = acc_w[vi];
                float sum = wv.x + wv.y + wv.z + wv.w;
                wv = sum > 0.0f ? wv / sum : vec4(1.0f, 0.0f, 0.0f, 0.0f);
                for (int k = 0; k < 4; k++) {
                    if (wv[k] < SKIN_WEIGHT_TRIM) wv[k] = 0.0f;
                }
                sum = wv.x + wv.y + wv.z + wv.w;
                wv = sum > 0.0f ? wv / sum : vec4(1.0f, 0.0f, 0.0f, 0.0f);
                SkinVertex sv{};
                sv.joints = u8vec4((uint8_t)glm::min(acc_j[vi].x, 255u), (uint8_t)glm::min(acc_j[vi].y, 255u), (uint8_t)glm::min(acc_j[vi].z, 255u), (uint8_t)glm::min(acc_j[vi].w, 255u));
                int q[4], q_sum = 0, q_max = 0;
                for (int k = 0; k < 4; k++) { q[k] = (int)glm::round(wv[k] * 255.0f); q_sum += q[k]; if (q[k] > q[q_max]) q_max = k; }
                q[q_max] += 255 - q_sum;
                sv.weights = u8vec4((uint8_t)q[0], (uint8_t)q[1], (uint8_t)q[2], (uint8_t)q[3]);
                r_skin[base + vi] = sv;
            }
        }

        for (uint32_t fi = 0; fi < mesh->mNumFaces; fi++) {
            const aiFace& face = mesh->mFaces[fi];
            if (face.mNumIndices != 3) continue;
            r_indices.push_back(base + face.mIndices[0]);
            r_indices.push_back(base + face.mIndices[mirrored ? 2 : 1]);
            r_indices.push_back(base + face.mIndices[mirrored ? 1 : 2]);
        }
    }

    for (uint32_t c = 0; c < p_node->mNumChildren; c++)
        _gather_node(p_scene, p_node->mChildren[c], world, p_slot_of, r_verts, r_render, r_skin, r_vert_slots, r_proxy, in_proxy, r_src);
}

static bool _near(const mat4& p_a, const mat4& p_b, float p_eps)
{
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            if (std::abs(p_a[c][r] - p_b[c][r]) > p_eps) return false;
        }
    }
    return true;
}

static void _fix_bind_space(const aiScene* p_scene, GatheredMesh& r_src)
{
    if (r_src.joints.empty()) return;
    std::vector<mat4> rest(r_src.joints.size());
    for (size_t j = 0; j < r_src.joints.size(); j++) {
        const aiNode* node = p_scene->mRootNode->FindNode(r_src.joints[j].c_str());
        if (!node) return;
        mat4 m(1.0f);
        for (const aiNode* n = node; n; n = n->mParent) m = _to_glm(n->mTransformation) * m;
        rest[j] = m * r_src.inverse_binds[j];
    }
    const mat4 offset = rest[0];
    const float eps = 1e-3f * std::max(1.0f, length(vec3(offset[3])));
    if (_near(offset, mat4(1.0f), eps)) return;
    for (const mat4& m : rest) {
        if (!_near(m, offset, eps)) return;
    }
    const mat4 fix = inverse(offset);
    for (mat4& b : r_src.inverse_binds) b = b * fix;
    log_write("MeshCooker: bind pose was in a different space than the skeleton, rebased onto the rest pose.");
}

bool _gather_scene(const aiScene* p_scene, std::vector<SrcVert>& r_verts, std::vector<uint32_t>& r_indices, std::vector<SkinVertex>& r_skin, std::vector<uint32_t>& r_proxy, GatheredMesh& r_src)
{
    const std::vector<uint32_t> slots = MeshCooker::material_slots(p_scene);
    std::vector<uint32_t> slot_of(p_scene->mNumMaterials, 0u);
    for (uint32_t s = 0; s < (uint32_t)slots.size(); ++s) slot_of[slots[s]] = s;
    r_src.slot_count = std::max(1u, (uint32_t)slots.size());

    _gather_node(p_scene, p_scene->mRootNode, aiMatrix4x4(), slot_of, r_verts, r_indices, r_skin, r_src.vertex_slots, r_proxy, false, r_src);
    if (r_src.joints.size() > MESH_MAX_JOINTS) {
        log_write("MeshCooker: %zu bones is over the limit of %u, importing without skinning.", r_src.joints.size(), MESH_MAX_JOINTS);
        r_skin.clear();
    }
    if (!r_skin.empty()) {
        r_skin.resize(r_verts.size(), SKIN_RIGID);
        _fix_bind_space(p_scene, r_src);
    }
    return !r_verts.empty() && !r_indices.empty();
}

void _pack_vertices(std::vector<SrcVert>& r_verts, GatheredMesh& r_src)
{
    vec3 pmin = r_verts[0].p, pmax = r_verts[0].p;
    vec2 uvmin = r_verts[0].uv, uvmax = r_verts[0].uv;
    for (const SrcVert& v : r_verts) {
        pmin = glm::min(pmin, v.p); pmax = glm::max(pmax, v.p);
        uvmin = glm::min(uvmin, v.uv); uvmax = glm::max(uvmax, v.uv);
    }
    const vec3 pextent = pmax - pmin;
    const vec2 uvextent = uvmax - uvmin;
    const vec3 inv_pext = vec3(pextent.x > 0.0f ? 1.0f / pextent.x : 0.0f, pextent.y > 0.0f ? 1.0f / pextent.y : 0.0f, pextent.z > 0.0f ? 1.0f / pextent.z : 0.0f);
    const vec2 inv_uvext = vec2(uvextent.x > 0.0f ? 1.0f / uvextent.x : 0.0f, uvextent.y > 0.0f ? 1.0f / uvextent.y : 0.0f);

    r_src.vertices.reserve(r_verts.size());
    for (SrcVert& v : r_verts) {
        const vec3 np = clamp((v.p - pmin) * inv_pext, 0.0f, 1.0f);
        const vec2 nu = clamp((v.uv - uvmin) * inv_uvext, 0.0f, 1.0f);
        const float nl = length(v.n);
        const vec3 nrm = nl > 1e-6f ? v.n / nl : vec3(0.0f, 0.0f, 1.0f);
        Vertex out{};
        out.position = u16vec3((uint16_t)glm::round(np.x * 65535.0f), (uint16_t)glm::round(np.y * 65535.0f), (uint16_t)glm::round(np.z * 65535.0f));
        out.normal = _oct_encode(nrm);
        out.uv = u16vec2((uint16_t)glm::round(nu.x * 65535.0f), (uint16_t)glm::round(nu.y * 65535.0f));
        r_src.vertices.push_back(out);

        v.p = pmin + (vec3(out.position) / 65535.0f) * pextent;
    }

    r_src.pos_min = pmin;
    r_src.pos_extent = pextent;
    r_src.uv_min = uvmin;
    r_src.uv_extent = uvextent;
    r_src.bounds_sphere = vec4((pmin + pmax) * 0.5f, length(pextent) * 0.5f);
}

std::pair<uint32_t, uint32_t> _build_meshlets(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_idx, uint32_t p_lod, std::vector<uint32_t>& r_flat, GatheredMesh& r_src)
{
    const float cone_weight = 0.0f;
    const uint32_t max_tris = MeshCooker::MESHLET_TRIS;

    const size_t max_meshlets = meshopt_buildMeshletsBound(p_idx.size(), MeshCooker::MESHLET_VERTS, max_tris);
    std::vector<meshopt_Meshlet> meshlets(max_meshlets);
    std::vector<unsigned int> mv(max_meshlets * MeshCooker::MESHLET_VERTS);
    std::vector<unsigned char> mt(max_meshlets * max_tris * 3);

    const size_t count = meshopt_buildMeshlets(meshlets.data(), mv.data(), mt.data(), p_idx.data(), p_idx.size(), &p_verts[0].p.x, p_verts.size(), sizeof(SrcVert), MeshCooker::MESHLET_VERTS, max_tris, cone_weight);

    const uint32_t begin = (uint32_t)r_src.meshlets.size();
    for (size_t mi = 0; mi < count; mi++) {
        const meshopt_Meshlet& ml = meshlets[mi];
        meshopt_optimizeMeshlet(&mv[ml.vertex_offset], &mt[ml.triangle_offset], ml.triangle_count, ml.vertex_count);

        const meshopt_Bounds b = meshopt_computeMeshletBounds(&mv[ml.vertex_offset], &mt[ml.triangle_offset], ml.triangle_count, &p_verts[0].p.x, p_verts.size(), sizeof(SrcVert));

        const uint32_t index_base = (uint32_t)r_flat.size();
        for (uint32_t t = 0; t < ml.triangle_count; t++) for (uint32_t k = 0; k < 3; k++) {
            r_flat.push_back(mv[ml.vertex_offset + mt[ml.triangle_offset + t * 3u + k]]);
        }
        const uint32_t index_count = ml.triangle_count * 3u;

        const vec4 cull_sphere = vec4(b.center[0], b.center[1], b.center[2], b.radius);
        r_src.meshlets.push_back(Meshlet{ index_base, index_count, cull_sphere, p_lod, 0u });
    }
    return { begin, (uint32_t)r_src.meshlets.size() };
}

void _finalize(GatheredMesh& r_src)
{
    const uint32_t tri_count = (uint32_t)r_src.indices.size() / 3;
    r_src.tri_slots.resize(tri_count);
    uint32_t mixed = 0;
    for (uint32_t t = 0; t < tri_count; ++t) {
        const uint32_t s0 = r_src.vertex_slots[r_src.indices[t * 3u + 0u]];
        const uint32_t s1 = r_src.vertex_slots[r_src.indices[t * 3u + 1u]];
        const uint32_t s2 = r_src.vertex_slots[r_src.indices[t * 3u + 2u]];
        if (s0 != s1 || s0 != s2) ++mixed;
        r_src.tri_slots[t] = s0;
    }
    if (mixed) log_write("MeshCooker: %u triangles span more than one material slot.", mixed);
    if (r_src.slot_count == 0) r_src.slot_count = 1;
}

static void _apply_import_transform(const MeshCooker::CookSettings& p_settings, std::vector<SrcVert>& r_verts, std::vector<SkinVertex>& r_skin, GatheredMesh& r_src)
{
    if (r_skin.empty()) {
        r_src.joints.clear();
        r_src.inverse_binds.clear();
    }
    const mat4 import = MeshCooker::import_matrix(p_settings);
    const mat4 import_inv = inverse(import);
    for (mat4& b : r_src.inverse_binds) b = b * import_inv;
    const bool rotate = p_settings.rotation != vec3(0.0f);
    const mat3 rot = mat3_cast(quat(radians(p_settings.rotation)));
    for (SrcVert& v : r_verts) {
        v.p *= p_settings.scale;
        if (rotate) {
            v.p = rot * v.p;
            v.n = rot * v.n;
        }
        v.p += p_settings.translation;
    }
    for (MeshMorphDelta& d : r_src.morphs) {
        d.position *= p_settings.scale;
        if (rotate) {
            d.position = rot * d.position;
            d.normal = rot * d.normal;
        }
    }
}

static constexpr float LOD_RATIOS[MESH_LOD_COUNT] = { 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f };
static constexpr float LOD_STALL_RATIO = 1.5f;
static constexpr float PROXY_ERROR_SCALE = 4.0f;
static constexpr float PROXY_MIN_ERROR_RADIUS = 0.01f;
static constexpr uint32_t LOD_MIN_TRIS = 16;
static constexpr float SIMPLIFY_NORMAL_WEIGHT = 0.5f;
static constexpr float SIMPLIFY_UV_WEIGHT = 0.25f;
static constexpr float SIMPLIFY_ATTRIBUTE_WEIGHTS[] = { SIMPLIFY_NORMAL_WEIGHT, SIMPLIFY_NORMAL_WEIGHT, SIMPLIFY_NORMAL_WEIGHT, SIMPLIFY_UV_WEIGHT, SIMPLIFY_UV_WEIGHT };
static constexpr size_t SIMPLIFY_ATTRIBUTE_COUNT = std::size(SIMPLIFY_ATTRIBUTE_WEIGHTS);
static_assert(offsetof(SrcVert, uv) == offsetof(SrcVert, n) + sizeof(vec3), "normal and uv must be contiguous floats");

static float _simplify_lod(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_lod0, float p_ratio, float p_scale, std::vector<uint32_t>& r_out)
{
    const size_t target = std::min(std::max<size_t>((size_t)((double)(p_lod0.size() / 3) * p_ratio), LOD_MIN_TRIS) * 3, p_lod0.size());
    r_out.resize(p_lod0.size());
    float error = 0.0f;
    size_t n = meshopt_simplifyWithAttributes(r_out.data(), p_lod0.data(), p_lod0.size(), &p_verts[0].p.x, p_verts.size(), sizeof(SrcVert), &p_verts[0].n.x, sizeof(SrcVert),
        SIMPLIFY_ATTRIBUTE_WEIGHTS, SIMPLIFY_ATTRIBUTE_COUNT, nullptr, target, FLT_MAX, meshopt_SimplifyLockBorder | meshopt_SimplifyErrorAbsolute, &error);
    if ((float)n > (float)target * LOD_STALL_RATIO) {
        float sloppy = 0.0f;
        n = meshopt_simplifySloppy(r_out.data(), p_lod0.data(), p_lod0.size(), &p_verts[0].p.x, p_verts.size(), sizeof(SrcVert), nullptr, target, FLT_MAX, &sloppy);
        error = std::max(error, sloppy * p_scale);
    }
    r_out.resize(n);
    if (n > 0) meshopt_optimizeVertexCache(r_out.data(), r_out.data(), r_out.size(), p_verts.size());
    return error;
}

using LodParts = std::array<std::vector<uint32_t>, MESH_GROUP_COUNT>;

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

static std::vector<std::vector<uint32_t>> _rank_hair_cards(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_hair)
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

static bool _hair_unbury(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_body, const GatheredMesh& p_src, const ImportStep& p_step, std::vector<uint32_t>& r_hair)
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

static float _hair_lod(const std::vector<SrcVert>& p_verts, const std::vector<std::vector<uint32_t>>& p_cards, size_t p_tri_count, size_t p_source_tris, uint32_t p_lod, LodParts& r_parts)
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

static void _add_lod(const std::vector<SrcVert>& p_verts, const LodParts& p_parts, float p_error, uint32_t p_flags, std::vector<uint32_t>& r_flat, GatheredMesh& r_src)
{
    const uint32_t lod = (uint32_t)r_src.lods.size();
    const uint32_t first = (uint32_t)r_src.meshlets.size();
    for (size_t group = 0; group < p_parts.size(); group++) {
        if (!p_parts[group].empty()) _build_meshlets(p_verts, p_parts[group], lod, r_flat, r_src);
        r_src.tri_groups.resize(r_flat.size() / 3, (uint8_t)group);
    }
    const uint32_t count = (uint32_t)r_src.meshlets.size() - first;
    if (count == 0) return;
    r_src.lods.push_back(MeshSourceLod{ first, count, p_error, p_flags });
}

bool _load_lods(const aiScene* p_scene, const MeshCooker::CookSettings& p_settings, const ImportStep& p_step, GatheredMesh& r_src)
{
    std::vector<SrcVert> verts; std::vector<uint32_t> indices; std::vector<SkinVertex> skin; std::vector<uint32_t> proxy;
    if (!_gather_scene(p_scene, verts, indices, skin, proxy, r_src)) return false;

    _apply_import_transform(p_settings, verts, skin, r_src);
    _pack_vertices(verts, r_src);
    p_step.report(MeshCooker::GATHER_SHARE);
    if (!skin.empty()) {
        r_src.skin_vertices = std::move(skin);
        if (!proxy.empty()) log_write("MeshCooker: skinned meshes don't use a proxy, ignoring the *_proxy objects.");
        proxy.clear();
    }

    std::array<std::vector<uint32_t>, 2> parts;
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        const uint32_t slot = r_src.vertex_slots[indices[i]];
        const bool hair = slot < r_src.hair_slots.size() && r_src.hair_slots[slot];
        parts[hair ? 1 : 0].insert(parts[hair ? 1 : 0].end(), indices.begin() + i, indices.begin() + i + 3);
    }
    const size_t hair_source_tris = parts[1].size() / 3;
    if (!_hair_unbury(verts, parts[0], r_src, p_step, parts[1])) return false;
    for (std::vector<uint32_t>& part : parts) {
        if (!part.empty()) meshopt_optimizeVertexCache(part.data(), part.data(), part.size(), verts.size());
    }
    if (!parts[1].empty()) log_write("MeshCooker: %zu hair triangles kept as their own part.", parts[1].size() / 3);
    const float scale = meshopt_simplifyScale(&verts[0].p.x, verts.size(), sizeof(SrcVert));
    const ImportStep lod_step = p_step.sub(MeshCooker::GATHER_SHARE, MeshCooker::BUILD_END);

    std::vector<uint32_t> flat;
    flat.reserve(indices.size() * 2);
    const std::vector<std::vector<uint32_t>> cards = _rank_hair_cards(verts, parts[1]);
    const size_t hair_tris = parts[1].size() / 3;
    const auto lod_build = [&](uint32_t p_lod, LodParts& r_parts) {
        float body = 0.0f;
        float hair = 0.0f;
        if (p_lod == 0) r_parts[MESH_GROUP_BODY] = parts[0];
        else if (!parts[0].empty()) body = _simplify_lod(verts, parts[0], LOD_RATIOS[p_lod], scale, r_parts[MESH_GROUP_BODY]);
        if (!cards.empty()) hair = _hair_lod(verts, cards, hair_tris, hair_source_tris, p_lod, r_parts);
        else if (p_lod == 0) r_parts[MESH_GROUP_HAIR_REST] = parts[1];
        else if (!parts[1].empty()) hair = _simplify_lod(verts, parts[1], LOD_RATIOS[p_lod], scale, r_parts[MESH_GROUP_HAIR_REST]);
        if (hair_tris) log_write("MeshCooker: LOD%u error body %.5f hair %.5f.", p_lod, body, hair);
        return std::max(body, hair);
    };
    LodParts lod_parts;
    lod_build(0, lod_parts);
    _add_lod(verts, lod_parts, 0.0f, 0u, flat, r_src);
    if (r_src.lods.empty()) return false;

    float last_error = 0.0f;
    size_t last_count = indices.size();
    for (uint32_t l = 1; l < MESH_LOD_COUNT; l++) {
        if (p_step.cancelled()) return false;
        lod_step.report((float)l / (float)MESH_LOD_COUNT);
        lod_parts = {};
        const float error = std::max(lod_build(l, lod_parts), last_error);
        size_t simplified_count = 0;
        for (const std::vector<uint32_t>& part : lod_parts) simplified_count += part.size();
        if (simplified_count < 3 || (float)simplified_count > (float)last_count * 0.9f) break;
        _add_lod(verts, lod_parts, error, 0u, flat, r_src);
        last_error = error;
        last_count = simplified_count;
    }

    if (!proxy.empty()) {
        meshopt_optimizeVertexCache(proxy.data(), proxy.data(), proxy.size(), verts.size());
        const float proxy_error = std::max(last_error * PROXY_ERROR_SCALE, r_src.bounds_sphere.w * PROXY_MIN_ERROR_RADIUS);
        _add_lod(verts, LodParts{ proxy }, proxy_error, MESH_LOD_FLAG_PROXY, flat, r_src);
        log_write("MeshCooker: using %zu proxy triangles past LOD%u.", proxy.size() / 3, MESH_LOD_COUNT - 1);
    }

    r_src.indices = std::move(flat);
    _finalize(r_src);
    return true;
}

static void _collect_slots(const aiScene* p_scene, const aiNode* p_node, std::vector<uint32_t>& r_used)
{
    for (uint32_t i = 0; i < p_node->mNumMeshes; i++) {
        const aiMesh* mesh = p_scene->mMeshes[p_node->mMeshes[i]];
        if ((mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE) && mesh->mMaterialIndex < p_scene->mNumMaterials) r_used.push_back(mesh->mMaterialIndex);
    }
    for (uint32_t c = 0; c < p_node->mNumChildren; c++) _collect_slots(p_scene, p_node->mChildren[c], r_used);
}

std::vector<uint32_t> MeshCooker::material_slots(const aiScene* p_scene)
{
    std::vector<uint32_t> used;
    if (!p_scene || !p_scene->mRootNode) return used;
    _collect_slots(p_scene, p_scene->mRootNode, used);
    std::sort(used.begin(), used.end());
    used.erase(std::unique(used.begin(), used.end()), used.end());
    return used;
}

unsigned MeshCooker::import_flags() { return aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_GenSmoothNormals | aiProcess_GenUVCoords | aiProcess_LimitBoneWeights | aiProcess_ImproveCacheLocality | aiProcess_FlipUVs; }

mat4 MeshCooker::import_matrix(const CookSettings& p_settings)
{
    return translate(mat4(1.0f), p_settings.translation) * mat4_cast(quat(radians(p_settings.rotation))) * glm::scale(mat4(1.0f), vec3(p_settings.scale));
}

static vec3 _read_vec3(const toml::node_view<toml::node>& p_node, const vec3& p_fallback)
{
    const toml::array* arr = p_node.as_array();
    if (!arr || arr->size() != 3) return p_fallback;
    vec3 v = p_fallback;
    for (size_t i = 0; i < 3; i++) v[(int)i] = (float)(*arr)[i].value_or((double)p_fallback[(int)i]);
    return v;
}

bool MeshCooker::load_settings(const std::filesystem::path& p_mesh_asset, CookSettings& r_settings, std::filesystem::path& r_source)
{
    toml::table tbl;
    try { tbl = toml::parse_file(p_mesh_asset.string()); }
    catch (const toml::parse_error&) { return false; }
    const toml::node_view<toml::node> rec = tbl["import"];
    const std::string source = rec["source"].value_or(std::string());
    if (source.empty()) return false;

    r_source = std::filesystem::path(source);
    r_settings.translation = _read_vec3(rec["translation"], r_settings.translation);
    r_settings.rotation = _read_vec3(rec["rotation"], r_settings.rotation);
    r_settings.scale = (float)rec["scale"].value_or((double)r_settings.scale);
    r_settings.generate_materials = rec["generate_materials"].value_or(r_settings.generate_materials);
    if (const toml::table* import = rec.as_table()) collision_settings_read(*import, r_settings.collision);
    return true;
}

static std::string _slot_name(const aiMaterial* p_material)
{
    aiString name;
    if (p_material->Get(AI_MATKEY_NAME, name) != AI_SUCCESS) return {};
    std::string out = name.C_Str();
    const bool utf8 = out.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, out.data(), (int)out.size(), nullptr, 0) > 0;
    std::erase_if(out, [&](char c) { return (unsigned char)c < 0x20 || c == 0x7F || (!utf8 && (unsigned char)c >= 0x80); });
    return out;
}

Error MeshCooker::cook_scene(const Job& p_job, const aiScene* p_scene)
{
    using enum Error;

    const ImportStep& step = p_job.step;
    const aiScene* scene = p_scene;
    if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode || scene->mNumMeshes == 0) {
        log_write("MeshCooker: no usable scene in %s", p_job.source.string().c_str());
        return FAILED;
    }

    GatheredMesh src;
    src.hair_slots = p_job.hair_slots;
    src.hair_masks = p_job.hair_masks;
    const bool ok = _load_lods(scene, p_job.settings, step, src);
    if (step.cancelled()) return CANCELED;
    if (!ok) { log_write("MeshCooker: %s produced no geometry", p_job.source.string().c_str()); return FAILED; }

    step.report(BUILD_END);

    const bool skinned = !src.skin_vertices.empty();

    std::vector<uint32_t> sdf;
    if (!skinned && src.bounds_sphere.w >= SDF_MIN_RADIUS) {
        std::vector<vec3> positions(src.vertices.size());
        std::vector<uint32_t> slots(src.vertices.size(), 0u);
        for (size_t i = 0; i < src.vertices.size(); i++) {
            positions[i] = src.pos_min + (vec3(src.vertices[i].position) / 65535.0f) * src.pos_extent;
            if (i < src.vertex_slots.size()) slots[i] = src.vertex_slots[i];
        }
        std::vector<uint32_t> indices;
        for (const Meshlet& c : src.meshlets) {
            if (c.lod != 0) continue;
            indices.insert(indices.end(), src.indices.begin() + c.index_base, src.indices.begin() + c.index_base + c.index_count);
        }
        SdfCooker::Stats stats;
        const ImportStep sdf_step = step.sub(BUILD_END, SDF_END);
        sdf = SdfCooker::bake(positions, slots, indices, &sdf_step, stats);
        if (step.cancelled()) return CANCELED;
        if (sdf.empty()) log_write("MeshCooker: %s: no sdf", p_job.source.string().c_str());
        else log_write("MeshCooker: %s: sdf voxel=%.3f dims=%ux%ux%u words=%u", p_job.source.string().c_str(), stats.voxel, stats.dims.x, stats.dims.y, stats.dims.z, stats.words);
    }

    MeshSource out;
    out.positions.resize(src.vertices.size());
    out.attributes.resize(src.vertices.size());
    for (size_t i = 0; i < src.vertices.size(); i++) {
        out.positions[i] = { src.vertices[i].position, 0 };
        out.attributes[i] = { src.vertices[i].normal, src.vertices[i].uv };
    }
    out.skin = std::move(src.skin_vertices);
    out.indices = std::move(src.indices);
    out.tri_slots = std::move(src.tri_slots);
    out.meshlets = std::move(src.meshlets);
    out.lods = std::move(src.lods);
    out.slot_count = src.slot_count;
    out.tri_groups = std::move(src.tri_groups);
    out.pos_min = src.pos_min;
    out.pos_extent = src.pos_extent;
    out.uv_min = src.uv_min;
    out.uv_extent = src.uv_extent;
    out.bounds_sphere = src.bounds_sphere;
    if (skinned) {
        out.rig.skeleton = p_job.guid;
        out.rig.joints = src.joints;
        out.rig.inverse_binds = src.inverse_binds;
        if (src.morph_names.size() > MESH_MAX_MORPHS) {
            log_write("MeshCooker: %zu face shapes is over the limit of %u, importing without them.", src.morph_names.size(), MESH_MAX_MORPHS);
        } else {
            out.morph_names = std::move(src.morph_names);
            out.morphs = std::move(src.morphs);
        }
    } else if (!src.morph_names.empty()) {
        log_write("MeshCooker: face shapes need a skinned mesh, ignoring %zu.", src.morph_names.size());
    }

    MeshData data;
    if (const char* why = mesh_build(out, data)) {
        log_write("MeshCooker: %s: %s", p_job.source.string().c_str(), why);
        return FAILED;
    }
    if (data.header.morph_count) log_write("MeshCooker: %s: %u face shapes, %.1f KB", p_job.source.string().c_str(), data.header.morph_count, (double)data.morphs.size() * 4.0 / 1024.0);
    if (skinned && data.header.hair_tri_count) {
        const auto joint = [&](const char* p_name) {
            const auto found = std::find(data.rig.joints.begin(), data.rig.joints.end(), p_name);
            return found == data.rig.joints.end() ? -1 : (int32_t)(found - data.rig.joints.begin());
        };
        const auto at = [&](int32_t p_joint) { return vec3(inverse(data.rig.inverse_binds[p_joint])[3]); };
        const int32_t left = joint("eye.L"), right = joint("eye.R");
        const float spacing = left < 0 || right < 0 ? 0.0f : length(at(left) - at(right));
        const float scale = spacing > 1e-5f ? spacing / CharacterIdle::EYE_SPACING : 1.0f;
        if (HairSim::bake(data, joint("head"), scale, data.hair_grid) != OK) log_write("MeshCooker: %s: no hair physics grid", p_job.source.string().c_str());
    }
    data.collision = p_job.collision;
    data.sdf = std::move(sdf);
    if (skinned && p_job.skeleton_data) {
        Skeleton skeleton = *p_job.skeleton_data;
        skeleton.guid = p_job.guid;
        if (skeleton.encode(data.skeleton) != OK) {
            log_write("MeshCooker: %s: skeleton too large", p_job.source.string().c_str());
            return FAILED;
        }
    }
    if (!mesh_write(p_job.content_bin, p_job.guid, data)) {
        log_write("MeshCooker: couldn't write '%s'", p_job.content_bin.string().c_str());
        return FAILED;
    }

    toml::table tbl {
        { "asset", toml::table{
            { "version", static_cast<int64_t>(ASSET_VERSION) },
            { "guid", p_job.guid.to_string() },
            { "type", static_cast<int64_t>(AssetType::MESH) } }},
        { "import", toml::table{
            { "source", p_job.source.generic_string() },
            { "translation", toml::array{ p_job.settings.translation.x, p_job.settings.translation.y, p_job.settings.translation.z } },
            { "rotation", toml::array{ p_job.settings.rotation.x, p_job.settings.rotation.y, p_job.settings.rotation.z } },
            { "scale", static_cast<double>(p_job.settings.scale) },
            { "generate_materials", p_job.settings.generate_materials } }},
        { std::string(asset_type_section(AssetType::MESH)), toml::table{
            { "skinned", skinned } }},
    };
    collision_settings_write(*tbl["import"].as_table(), p_job.settings.collision);
    if (!p_job.collision.empty()) tbl[asset_type_section(AssetType::MESH)].as_table()->insert_or_assign("collision", true);
    toml::array slots;
    for (Guid m : p_job.materials) slots.push_back(m.valid() ? m.to_string() : std::string{});
    tbl[asset_type_section(AssetType::MESH)].as_table()->insert_or_assign("materials", std::move(slots));
    toml::array slot_names;
    for (uint32_t index : material_slots(p_scene)) slot_names.push_back(_slot_name(p_scene->mMaterials[index]));
    tbl[asset_type_section(AssetType::MESH)].as_table()->insert_or_assign("slot_names", std::move(slot_names));
    std::string text; { std::ostringstream ss; ss << tbl; text = ss.str(); }
    if (!write_file_atomic(p_job.dst_mesh_asset, text.data(), text.size())) return FAILED;

    step.report(1.0f);
    return OK;
}

static mat4 _node_world(const aiNode* p_node)
{
    mat4 m(1.0f);
    for (const aiNode* n = p_node; n; n = n->mParent) m = _to_glm(n->mTransformation) * m;
    return m;
}

static bool _is_ancestor(const aiNode* p_ancestor, const aiNode* p_node)
{
    for (const aiNode* n = p_node; n; n = n->mParent) {
        if (n == p_ancestor) return true;
    }
    return false;
}

static void _decompose(const mat4& p_m, JointTransform& r_t)
{
    r_t.translation = vec3(p_m[3]);
    r_t.scale = vec3(length(vec3(p_m[0])), length(vec3(p_m[1])), length(vec3(p_m[2])));
    if (determinant(mat3(p_m)) < 0.0f) r_t.scale.x = -r_t.scale.x;
    mat3 rot(1.0f);
    for (int c = 0; c < 3; c++) {
        if (r_t.scale[c] != 0.0f) rot[c] = vec3(p_m[c]) / r_t.scale[c];
    }
    r_t.rotation = normalize(quat_cast(rot));
}

static void _order_joints(const aiNode* p_node, int32_t p_parent, const std::unordered_set<const aiNode*>& p_marked, std::vector<const aiNode*>& r_nodes, std::vector<int32_t>& r_parents)
{
    int32_t self = p_parent;
    if (p_marked.contains(p_node)) {
        self = (int32_t)r_nodes.size();
        r_nodes.push_back(p_node);
        r_parents.push_back(p_parent);
    }
    for (uint32_t c = 0; c < p_node->mNumChildren; c++) _order_joints(p_node->mChildren[c], self, p_marked, r_nodes, r_parents);
}

bool SkeletonCooker::build(const aiScene* p_scene, const MeshCooker::CookSettings& p_settings, Skeleton& r_skeleton)
{
    r_skeleton = {};
    if (!p_scene || !p_scene->mRootNode) return false;

    std::vector<const aiNode*> bones;
    for (uint32_t m = 0; m < p_scene->mNumMeshes; m++) {
        const aiMesh* mesh = p_scene->mMeshes[m];
        for (uint32_t b = 0; b < mesh->mNumBones; b++) {
            const aiNode* node = p_scene->mRootNode->FindNode(mesh->mBones[b]->mName);
            if (!node) {
                log_write("SkeletonCooker: bone '%s' has no node in the scene.", mesh->mBones[b]->mName.C_Str());
                return false;
            }
            if (std::find(bones.begin(), bones.end(), node) == bones.end()) bones.push_back(node);
        }
    }
    if (bones.empty()) return false;

    const aiNode* root = nullptr;
    for (const aiNode* n = bones[0]; n && !root; n = n->mParent) {
        bool all = true;
        for (const aiNode* b : bones) all = all && _is_ancestor(n, b);
        if (all) root = n;
    }
    std::unordered_set<const aiNode*> marked;
    for (const aiNode* b : bones) {
        for (const aiNode* n = b; n; n = n->mParent) {
            marked.insert(n);
            if (n == root) break;
        }
    }

    std::vector<const aiNode*> nodes;
    _order_joints(root, SKELETON_NO_JOINT, marked, nodes, r_skeleton.parents);
    if (nodes.size() > SKELETON_MAX_JOINTS) {
        log_write("SkeletonCooker: %zu joints is over the limit of %u.", nodes.size(), SKELETON_MAX_JOINTS);
        return false;
    }

    const mat4 import = translate(mat4(1.0f), p_settings.translation) * mat4_cast(quat(radians(p_settings.rotation))) * glm::scale(mat4(1.0f), vec3(p_settings.scale));
    std::vector<mat4> global(nodes.size());
    r_skeleton.names.resize(nodes.size());
    r_skeleton.rest.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); i++) {
        r_skeleton.names[i] = nodes[i]->mName.C_Str();
        global[i] = import * _node_world(nodes[i]);
        const int32_t parent = r_skeleton.parents[i];
        _decompose(parent == SKELETON_NO_JOINT ? global[i] : inverse(global[parent]) * global[i], r_skeleton.rest[i]);
    }
    return true;
}

}
