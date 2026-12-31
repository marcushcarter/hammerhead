#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/import/sdf_cooker.h>
#include <editor/assets/import/hair_cooker.h>
#include <editor/assets/import/mesh_cooker_internal.h>
#include <editor/assets/import/model_cooker.h>
#include <editor/application/editor_context.h>
#include <editor/documents/mesh/character_idle.h>
#include <core/animation/hair_sim.h>
#include <core/assets/asset_common.h>
#include <core/threading/jobs.h>
#include <core/io/file_io.h>
#include <core/io/path.h>
#include <core/assets/mesh.h>
#include <core/project/project.h>
#include <assimp/config.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <meshoptimizer.h>
#include <glm/gtc/matrix_transform.hpp>
#include <toml++/toml.hpp>
#include <SDL3/SDL_stdinc.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <core/io/image_io.h>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>
#include <editor/assets/import/asset_import_tracker.h>
#include <drivers/toml/toml_helpers.h>
#include <assimp/postprocess.h>
#include <assimp/matrix3x3.h>
#include <glm/gtc/quaternion.hpp>
#include <utility>
#include <core/base/error.h>
#include <cctype>
#include <string_view>

namespace hh {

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

using namespace glm;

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
    if (!hair_unbury(verts, parts[0], r_src, p_step, parts[1])) return false;
    for (std::vector<uint32_t>& part : parts) {
        if (!part.empty()) meshopt_optimizeVertexCache(part.data(), part.data(), part.size(), verts.size());
    }
    if (!parts[1].empty()) log_write("MeshCooker: %zu hair triangles kept as their own part.", parts[1].size() / 3);
    const float scale = meshopt_simplifyScale(&verts[0].p.x, verts.size(), sizeof(SrcVert));
    const ImportStep lod_step = p_step.sub(MeshCooker::GATHER_SHARE, MeshCooker::BUILD_END);

    std::vector<uint32_t> flat;
    flat.reserve(indices.size() * 2);
    const std::vector<std::vector<uint32_t>> cards = hair_rank_cards(verts, parts[1]);
    const size_t hair_tris = parts[1].size() / 3;
    const auto lod_build = [&](uint32_t p_lod, LodParts& r_parts) {
        float body = 0.0f;
        float hair = 0.0f;
        if (p_lod == 0) r_parts[MESH_GROUP_BODY] = parts[0];
        else if (!parts[0].empty()) body = _simplify_lod(verts, parts[0], LOD_RATIOS[p_lod], scale, r_parts[MESH_GROUP_BODY]);
        if (!cards.empty()) hair = hair_lod(verts, cards, hair_tris, hair_source_tris, p_lod, r_parts);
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

static bool _is_utf8(const std::string& p_text)
{
    const char* at = p_text.c_str();
    size_t left = p_text.size();
    while (left) {
        if (SDL_StepUTF8(&at, &left) == SDL_INVALID_UNICODE_CODEPOINT) return false;
    }
    return true;
}

static std::string _slot_name(const aiMaterial* p_material)
{
    aiString name;
    if (p_material->Get(AI_MATKEY_NAME, name) != AI_SUCCESS) return {};
    std::string out = name.C_Str();
    const bool utf8 = _is_utf8(out);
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

}
