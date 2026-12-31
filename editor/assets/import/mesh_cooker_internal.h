#pragma once
#include <editor/assets/import/mesh_cooker.h>
#include <core/assets/mesh.h>
#include <assimp/config.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <array>
#include <string>
#include <vector>
#include <assimp/postprocess.h>
#include <assimp/matrix3x3.h>

namespace hh {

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

static inline mat4 _to_glm(const aiMatrix4x4& m)
{
    return mat4(m.a1, m.b1, m.c1, m.d1, m.a2, m.b2, m.c2, m.d2, m.a3, m.b3, m.c3, m.d3, m.a4, m.b4, m.c4, m.d4);
}

static constexpr float SIMPLIFY_NORMAL_WEIGHT = 0.5f;
static constexpr float SIMPLIFY_UV_WEIGHT = 0.25f;
static constexpr float SIMPLIFY_ATTRIBUTE_WEIGHTS[] = { SIMPLIFY_NORMAL_WEIGHT, SIMPLIFY_NORMAL_WEIGHT, SIMPLIFY_NORMAL_WEIGHT, SIMPLIFY_UV_WEIGHT, SIMPLIFY_UV_WEIGHT };

static constexpr size_t SIMPLIFY_ATTRIBUTE_COUNT = std::size(SIMPLIFY_ATTRIBUTE_WEIGHTS);
static_assert(offsetof(SrcVert, uv) == offsetof(SrcVert, n) + sizeof(vec3), "normal and uv must be contiguous floats");

using LodParts = std::array<std::vector<uint32_t>, MESH_GROUP_COUNT>;

}
