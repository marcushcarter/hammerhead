#include <editor/assets/preview/preview_shapes.h>
#include <editor/assets/builtin/builtin_meshes.h>
#include <editor/assets/import/mesh_cooker.h>
#include <core/base/error.h>
#include <core/io/embedded_resource.h>
#include <core/io/path.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <vector>

namespace hh {

static constexpr uint32_t REVISION = 3;
static constexpr float HALF = 0.5f;

static constexpr uint32_t CLOTH_CELLS = 80;
static constexpr float CLOTH_HALF_SIZE = 0.95f;
static constexpr float CLOTH_FOLD_START = 0.55f;
static constexpr float CLOTH_FOLD_DEPTH = 0.2f;
static constexpr float CLOTH_THICKNESS = 0.003f;

static constexpr float FLUID_CELL = 0.014f;
static constexpr vec3 FLUID_MIN = vec3(-0.56f, -0.04f, -0.56f);
static constexpr ivec3 FLUID_DIMS = ivec3(81, 66, 81);
static constexpr int FLUID_SPIKES = 7;

static constexpr float PLANE_TILT_DEG = -33.2107f;

struct ShapeInfo
{
    const char* name;
    float turn_deg;
    float tilt_deg;
    float height;
    vec3 center;
};

static constexpr ShapeInfo SHAPES[] = {
    { "plane", 0.0f, PLANE_TILT_DEG, 1.3264f, vec3(0.0018f, 0.5554f, 0.1946f) },
    { "sphere", 0.0f, 0.0f, 1.0f, vec3(0.0f, 0.4721f, 0.0829f) },
    { "cube", 45.0f, 0.0f, 0.7857f, vec3(-0.0036f, 0.4f, -0.1f) },
    { "shader_ball", -34.0f, 0.0f, 1.0f, vec3(0.0f, 0.5f, -0.02f) },
    { "cloth", -20.0f, 0.0f, 0.8357f, vec3(0.0f, 0.5071f, 0.0196f) },
    { "fluid", 0.0f, 0.0f, 0.832f, vec3(0.018f, 0.4196f, -0.1286f) },
};
static_assert(std::size(SHAPES) == (size_t)PreviewShape::COUNT);

struct Surface
{
    std::vector<vec3> positions;
    std::vector<vec3> normals;
    std::vector<vec2> uvs;
    std::vector<uvec3> triangles;

    uint32_t vertex(const vec3& p_position, const vec3& p_normal, const vec2& p_uv)
    {
        positions.push_back(p_position);
        normals.push_back(p_normal);
        uvs.push_back(p_uv);
        return (uint32_t)positions.size() - 1;
    }

    void quad(const vec3& p_normal, const vec3& p_right, const vec3& p_up, float p_offset)
    {
        const vec3 c = p_normal * p_offset;
        const uint32_t a = vertex(c - p_right * HALF - p_up * HALF, p_normal, vec2(0, 0));
        const uint32_t b = vertex(c + p_right * HALF - p_up * HALF, p_normal, vec2(1, 0));
        const uint32_t d = vertex(c + p_right * HALF + p_up * HALF, p_normal, vec2(1, 1));
        const uint32_t e = vertex(c - p_right * HALF + p_up * HALF, p_normal, vec2(0, 1));
        triangles.push_back(uvec3(a, b, d));
        triangles.push_back(uvec3(a, d, e));
    }

    void smooth_normals()
    {
        normals.assign(positions.size(), vec3(0.0f));
        for (const uvec3& t : triangles) {
            const vec3 n = cross(positions[t.y] - positions[t.x], positions[t.z] - positions[t.x]);
            normals[t.x] += n;
            normals[t.y] += n;
            normals[t.z] += n;
        }
        for (vec3& n : normals) {
            const float len = length(n);
            n = len > 0.0f ? n / len : vec3(0.0f, 1.0f, 0.0f);
        }
    }

    std::string obj() const
    {
        std::string out;
        out.reserve(positions.size() * 96 + triangles.size() * 48);
        char line[160];
        for (size_t i = 0; i < positions.size(); i++) {
            const vec3& p = positions[i];
            const vec3& n = normals[i];
            std::snprintf(line, sizeof(line), "v %.6f %.6f %.6f\nvn %.6f %.6f %.6f\nvt %.6f %.6f\n", p.x, p.y, p.z, n.x, n.y, n.z, uvs[i].x, uvs[i].y);
            out += line;
        }
        for (const uvec3& t : triangles) {
            const uvec3 f = t + 1u;
            std::snprintf(line, sizeof(line), "f %u/%u/%u %u/%u/%u %u/%u/%u\n", f.x, f.x, f.x, f.y, f.y, f.y, f.z, f.z, f.z);
            out += line;
        }
        return out;
    }
};

static void _cube(Surface& r_out)
{
    static constexpr vec3 SIDES[] = { vec3(0, 0, 1), vec3(1, 0, 0), vec3(0, 0, -1), vec3(-1, 0, 0) };
    for (const vec3& n : SIDES) r_out.quad(n, cross(vec3(0, 1, 0), n), vec3(0, 1, 0), HALF);
    r_out.quad(vec3(0, 1, 0), vec3(1, 0, 0), vec3(0, 0, -1), HALF);
    r_out.quad(vec3(0, -1, 0), vec3(1, 0, 0), vec3(0, 0, 1), HALF);
}

static void _sphere(Surface& r_out)
{
    const uint32_t row = BuiltinMeshes::SPHERE_SEGMENTS + 1;
    for (uint32_t y = 0; y <= BuiltinMeshes::SPHERE_RINGS; y++) {
        const float v = (float)y / (float)BuiltinMeshes::SPHERE_RINGS;
        const float theta = v * pi<float>();
        for (uint32_t x = 0; x < row; x++) {
            const float u = (float)x / (float)BuiltinMeshes::SPHERE_SEGMENTS;
            const float phi = u * two_pi<float>();
            const vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta), -std::sin(theta) * std::sin(phi));
            r_out.vertex(n * HALF, n, vec2(u, 1.0f - v));
        }
    }
    for (uint32_t y = 0; y < BuiltinMeshes::SPHERE_RINGS; y++) {
        for (uint32_t x = 0; x + 1 < row; x++) {
            const uint32_t a = y * row + x;
            if (y != 0) r_out.triangles.push_back(uvec3(a, a + row, a + 1));
            if (y + 1 != BuiltinMeshes::SPHERE_RINGS) r_out.triangles.push_back(uvec3(a + 1, a + row, a + row + 1));
        }
    }
}

static vec3 _cloth_point(float p_x, float p_z)
{
    const float s = std::sqrt(p_x * p_x + p_z * p_z);
    const float a = std::atan2(p_z, p_x);
    const float theta = std::min(s / HALF, half_pi<float>());
    const float over = std::max(s - HALF * half_pi<float>(), 0.0f);
    const float fold = std::max(s - CLOTH_FOLD_START, 0.0f);
    const float depth = CLOTH_FOLD_DEPTH * (1.0f - std::exp(-4.5f * fold * fold));
    const float rho = HALF * std::sin(theta) + 0.12f * over + depth * (0.5f + 0.5f * std::cos(8.0f * a) + 0.15f * std::cos(13.0f * a + 1.3f));
    return vec3(rho * std::cos(a), HALF * std::cos(theta) - over, rho * std::sin(a));
}

static void _cloth(Surface& r_out)
{
    const uint32_t row = CLOTH_CELLS + 1;
    for (uint32_t z = 0; z < row; z++) {
        for (uint32_t x = 0; x < row; x++) {
            const vec2 uv((float)x / CLOTH_CELLS, (float)z / CLOTH_CELLS);
            const vec2 p = (uv * 2.0f - 1.0f) * CLOTH_HALF_SIZE;
            r_out.vertex(_cloth_point(p.x, p.y), vec3(0.0f), vec2(uv.x, 1.0f - uv.y));
        }
    }
    for (uint32_t z = 0; z < CLOTH_CELLS; z++) {
        for (uint32_t x = 0; x < CLOTH_CELLS; x++) {
            const uint32_t a = z * row + x;
            r_out.triangles.push_back(uvec3(a, a + row, a + 1));
            r_out.triangles.push_back(uvec3(a + 1, a + row, a + row + 1));
        }
    }
    r_out.smooth_normals();
    const uint32_t count = (uint32_t)r_out.positions.size();
    const size_t faces = r_out.triangles.size();
    for (uint32_t i = 0; i < count; i++) {
        const vec3 p = r_out.positions[i];
        const vec3 n = r_out.normals[i];
        const vec2 uv = r_out.uvs[i];
        r_out.vertex(p - n * CLOTH_THICKNESS, -n, uv);
    }
    for (size_t i = 0; i < faces; i++) {
        const uvec3 t = r_out.triangles[i] + count;
        r_out.triangles.push_back(uvec3(t.x, t.z, t.y));
    }
}

static float _blend(float p_a, float p_b, float p_k)
{
    const float t = std::clamp(0.5f + 0.5f * (p_b - p_a) / p_k, 0.0f, 1.0f);
    return p_b + (p_a - p_b) * t - p_k * t * (1.0f - t);
}

static float _crown_radius(float p_h)
{
    return 0.31f + 0.32f * std::pow(p_h, 1.6f);
}

struct FluidDrops
{
    static constexpr vec4 LOOSE[] = { vec4(-0.404f, 0.661f, -0.154f, 0.042f), vec4(0.271f, 0.678f, -0.261f, 0.048f), vec4(0.383f, 0.796f, -0.422f, 0.042f) };
    vec4 tips[FLUID_SPIKES];

    FluidDrops()
    {
        for (int i = 0; i < FLUID_SPIKES; i++) {
            const float k = (float)i;
            const float a = two_pi<float>() * k / (float)FLUID_SPIKES;
            const float h = 0.4f + 0.04f * std::sin(k * 2.1f);
            const float r = _crown_radius(h);
            tips[i] = vec4(r * std::cos(a), h, r * std::sin(a), 0.036f + 0.006f * std::sin(k * 1.7f));
        }
    }
};

static float _ball(const vec3& p_p, const vec4& p_ball)
{
    return length(p_p - vec3(p_ball)) - p_ball.w;
}

static float _fluid_distance(const vec3& p_p, const FluidDrops& p_drops)
{
    const float r = std::sqrt(p_p.x * p_p.x + p_p.z * p_p.z);
    const float a = std::atan2(p_p.z, p_p.x);
    const float h = p_p.y;
    const float base = std::max(r - 0.3f, std::abs(h - 0.03f) - 0.03f);

    const float lobe = 0.5f + 0.5f * std::cos((float)FLUID_SPIKES * a);
    const float top = 0.2f + 0.2f * lobe * lobe;
    const float hc = std::clamp(h, 0.0f, 0.5f);
    const float wall = std::max((std::abs(r - _crown_radius(hc)) - (0.040f - 0.030f * hc)) * 0.75f, std::max((h - top) * 0.6f, -h));
    float d = _blend(base, wall, 0.06f);
    for (const vec4& b : p_drops.tips) d = _blend(d, _ball(p_p, b), 0.04f);
    for (const vec4& b : FluidDrops::LOOSE) d = std::min(d, _ball(p_p, b));
    return d;
}

static void _fluid(Surface& r_out)
{
    const FluidDrops drops;
    const ivec3 dims = FLUID_DIMS;
    const auto index = [&](const ivec3& p) { return ((size_t)p.z * dims.y + p.y) * dims.x + p.x; };
    const auto point = [&](const ivec3& p) { return FLUID_MIN + vec3(p) * FLUID_CELL; };
    std::vector<float> field((size_t)dims.x * dims.y * dims.z);
    ivec3 c;
    for (c.z = 0; c.z < dims.z; c.z++)
        for (c.y = 0; c.y < dims.y; c.y++)
            for (c.x = 0; c.x < dims.x; c.x++) field[index(c)] = _fluid_distance(point(c), drops);

    static constexpr uint32_t NONE = UINT32_MAX;
    std::vector<uint32_t> ids(field.size(), NONE);
    for (c.z = 0; c.z + 1 < dims.z; c.z++) {
        for (c.y = 0; c.y + 1 < dims.y; c.y++) {
            for (c.x = 0; c.x + 1 < dims.x; c.x++) {
                vec3 sum(0.0f);
                int hits = 0;
                for (int axis = 0; axis < 3; axis++) {
                    for (int k = 0; k < 4; k++) {
                        ivec3 a = c;
                        a[(axis + 1) % 3] += k & 1;
                        a[(axis + 2) % 3] += k >> 1;
                        ivec3 b = a;
                        b[axis]++;
                        const float da = field[index(a)];
                        const float db = field[index(b)];
                        if ((da < 0.0f) == (db < 0.0f)) continue;
                        sum += mix(point(a), point(b), da / (da - db));
                        hits++;
                    }
                }
                if (hits == 0) continue;
                const vec3 p = sum / (float)hits;
                const float r = std::sqrt(p.x * p.x + p.z * p.z);
                const vec2 dir = r > 1e-5f ? vec2(p.x, p.z) / r : vec2(0.0f);
                ids[index(c)] = r_out.vertex(p, vec3(0.0f), dir * (r + p.y) * 0.6f + 0.5f);
            }
        }
    }

    for (int axis = 0; axis < 3; axis++) {
        const int u = (axis + 1) % 3;
        const int v = (axis + 2) % 3;
        for (c.z = 0; c.z < dims.z; c.z++) {
            for (c.y = 0; c.y < dims.y; c.y++) {
                for (c.x = 0; c.x < dims.x; c.x++) {
                    if (c[axis] + 1 >= dims[axis] || c[u] == 0 || c[v] == 0 || c[u] + 1 >= dims[u] || c[v] + 1 >= dims[v]) continue;
                    ivec3 next = c;
                    next[axis]++;
                    const bool inside = field[index(c)] < 0.0f;
                    if (inside == (field[index(next)] < 0.0f)) continue;
                    const auto id = [&](int p_u, int p_v) {
                        ivec3 q = c;
                        q[u] -= p_u;
                        q[v] -= p_v;
                        return ids[index(q)];
                    };
                    uvec4 q(id(1, 1), id(0, 1), id(0, 0), id(1, 0));
                    if (!inside) q = uvec4(q.w, q.z, q.y, q.x);
                    r_out.triangles.push_back(uvec3(q.x, q.y, q.z));
                    r_out.triangles.push_back(uvec3(q.x, q.z, q.w));
                }
            }
        }
    }
    r_out.smooth_normals();
}

static void _gather(const aiScene& p_scene, const aiNode& p_node, const aiMatrix4x4& p_parent, MaterialPreviewMesh& r_out)
{
    const aiMatrix4x4 world = p_parent * p_node.mTransformation;
    aiMatrix3x3 normal_matrix(world);
    normal_matrix.Inverse().Transpose();
    for (uint32_t m = 0; m < p_node.mNumMeshes; m++) {
        const aiMesh& mesh = *p_scene.mMeshes[p_node.mMeshes[m]];
        if (!mesh.HasNormals()) continue;
        for (uint32_t f = 0; f < mesh.mNumFaces; f++) {
            const aiFace& face = mesh.mFaces[f];
            if (face.mNumIndices != 3) continue;
            vec3 corners[3];
            MaterialPreviewMesh::Attributes a{};
            a.slot = mesh.mMaterialIndex;
            for (int k = 0; k < 3; k++) {
                const uint32_t v = face.mIndices[k];
                const aiVector3D p = world * mesh.mVertices[v];
                const aiVector3D n = (normal_matrix * mesh.mNormals[v]).NormalizeSafe();
                corners[k] = vec3(p.x, p.y, p.z);
                a.normals[k] = vec3(n.x, n.y, n.z);
                if (mesh.HasTextureCoords(0)) a.uvs[k] = vec2(mesh.mTextureCoords[0][v].x, mesh.mTextureCoords[0][v].y);
            }
            const vec3 e1 = corners[1] - corners[0];
            const vec3 e2 = corners[2] - corners[0];
            const vec3 facet = cross(e1, e2);
            if (dot(facet, facet) < 1e-20f) continue;
            r_out.triangles.push_back({ corners[0], e1, e2 });
            r_out.attributes.push_back(a);
        }
    }
    for (uint32_t c = 0; c < p_node.mNumChildren; c++) _gather(p_scene, *p_node.mChildren[c], world, r_out);
}

static void _place(const ShapeInfo& p_info, MaterialPreviewMesh& r_mesh)
{
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (const MaterialPreviewMesh::Triangle& t : r_mesh.triangles) {
        for (const vec3& p : { t.origin, t.origin + t.edge1, t.origin + t.edge2 }) {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
    }
    const float scale = p_info.height / std::max(hi.y - lo.y, 0.001f);
    const vec3 middle = (lo + hi) * 0.5f;
    const mat3 rotation = mat3_cast(angleAxis(radians(p_info.turn_deg), vec3(0, 1, 0)) * angleAxis(radians(p_info.tilt_deg), vec3(1, 0, 0)));
    for (MaterialPreviewMesh::Triangle& t : r_mesh.triangles) {
        t.origin = p_info.center + rotation * ((t.origin - middle) * scale);
        t.edge1 = rotation * t.edge1 * scale;
        t.edge2 = rotation * t.edge2 * scale;
    }
    for (MaterialPreviewMesh::Attributes& a : r_mesh.attributes) for (vec3& n : a.normals) n = rotation * n;
}

MaterialPreviewMesh preview_shape_load(PreviewShape p_shape)
{
    const ShapeInfo& info = SHAPES[(size_t)p_shape];
    char file[64];
    std::snprintf(file, sizeof(file), "preview_%s_r%u.trace", info.name, REVISION);
    const std::filesystem::path path = Paths::local_data(L"builtin") / file;
    MaterialPreviewMesh mesh;
    if (mesh.load(path)) return mesh;

    Assimp::Importer importer;
    const aiScene* scene = nullptr;
    if (p_shape == PreviewShape::SHADER_BALL) {
        const EmbeddedResource::Blob blob = EmbeddedResource::load(L"SHADER_BALL_GLB");
        if (blob) scene = importer.ReadFileFromMemory(blob.data, blob.size, MeshCooker::import_flags(), "glb");
    } else {
        Surface surface;
        switch (p_shape) {
            case PreviewShape::PLANE: surface.quad(vec3(0, 0, 1), vec3(1, 0, 0), vec3(0, 1, 0), 0.0f); break;
            case PreviewShape::SPHERE: _sphere(surface); break;
            case PreviewShape::CUBE: _cube(surface); break;
            case PreviewShape::CLOTH: _cloth(surface); break;
            default: _fluid(surface); break;
        }
        const std::string obj = surface.obj();
        scene = importer.ReadFileFromMemory(obj.data(), obj.size(), MeshCooker::import_flags(), "obj");
    }
    if (scene) _gather(*scene, *scene->mRootNode, aiMatrix4x4(), mesh);
    if (mesh.empty()) {
        log_write("PreviewShapes: couldn't build %s (%s)", info.name, importer.GetErrorString());
        return mesh;
    }
    if (p_shape != PreviewShape::SHADER_BALL) for (MaterialPreviewMesh::Attributes& a : mesh.attributes) a.slot = 0;
    _place(info, mesh);
    mesh.build();
    if (!mesh.save(path)) log_write("PreviewShapes: couldn't cache %s", info.name);
    return mesh;
}

}
