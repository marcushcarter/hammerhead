#include <editor/assets/builtin/builtin_meshes.h>
#include <editor/assets/human/human_shapes.h>
#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/import/skeleton_cooker.h>
#include <editor/assets/import/texture_cooker.h>
#include <core/assets/asset_common.h>
#include <core/assets/mesh.h>
#include <core/io/embedded_resource.h>
#include <core/io/file_io.h>
#include <core/io/path.h>
#include <core/threading/jobs.h>
#include <core/base/error.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>

namespace hh {

std::filesystem::path BuiltinMeshes::sphere_bin()
{
    char name[32];
    std::snprintf(name, sizeof(name), "sphere_r%u_v%u.bin", SPHERE_REVISION, MESH_VERSION);
    return Paths::local_data(L"builtin") / name;
}

static std::string _sphere_obj()
{
    const uint32_t seg = BuiltinMeshes::SPHERE_SEGMENTS;
    const uint32_t rings = BuiltinMeshes::SPHERE_RINGS;
    const float r = BuiltinMeshes::SPHERE_RADIUS;
    const float pi = 3.14159265358979f;

    std::string obj;
    obj.reserve((size_t)(seg + 1) * (rings + 1) * 96 + (size_t)seg * rings * 64);
    char line[128];
    for (uint32_t y = 0; y <= rings; ++y) {
        const float v = (float)y / (float)rings;
        const float theta = v * pi;
        for (uint32_t x = 0; x <= seg; ++x) {
            const float u = (float)x / (float)seg;
            const float phi = u * 2.0f * pi;
            const float nx = std::sin(theta) * std::cos(phi);
            const float ny = std::cos(theta);
            const float nz = -std::sin(theta) * std::sin(phi);
            std::snprintf(line, sizeof(line), "v %.7f %.7f %.7f\nvn %.7f %.7f %.7f\nvt %.7f %.7f\n", nx * r, ny * r, nz * r, nx, ny, nz, u, 1.0f - v);
            obj += line;
        }
    }
    const uint32_t row = seg + 1;
    for (uint32_t y = 0; y < rings; ++y) {
        for (uint32_t x = 0; x < seg; ++x) {
            const uint32_t a = y * row + x + 1;
            const uint32_t b = a + row;
            const uint32_t c = b + 1;
            const uint32_t d = a + 1;
            if (y != 0) {
                std::snprintf(line, sizeof(line), "f %u/%u/%u %u/%u/%u %u/%u/%u\n", a, a, a, b, b, b, d, d, d);
                obj += line;
            }
            if (y != rings - 1) {
                std::snprintf(line, sizeof(line), "f %u/%u/%u %u/%u/%u %u/%u/%u\n", d, d, d, b, b, b, c, c, c);
                obj += line;
            }
        }
    }
    return obj;
}

bool BuiltinMeshes::ensure_sphere()
{
    const std::filesystem::path bin = sphere_bin();
    AssetHeader ah{};
    if (read_asset_header(bin, ah) && ah.type == AssetType::MESH && ah.version == MESH_VERSION && ah.guid == SPHERE) return true;

    const std::string obj = _sphere_obj();
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFileFromMemory(obj.data(), obj.size(), MeshCooker::import_flags(), "obj");
    if (!scene) {
        log_write("BuiltinMeshes: sphere generation failed (%s)", importer.GetErrorString());
        return false;
    }

    MeshCooker::Job job;
    job.source = "builtin://sphere";
    job.dst_mesh_asset = std::filesystem::path(bin).replace_extension(".mesh");
    job.content_bin = bin;
    job.guid = SPHERE;
    if (MeshCooker::cook_scene(job, scene) != Error::OK) {
        log_write("BuiltinMeshes: sphere cook failed");
        return false;
    }
    return true;
}

static std::atomic<BuiltinMeshes::State> _human_state{ BuiltinMeshes::State::IDLE };


std::filesystem::path BuiltinMeshes::human_bin()
{
    char name[32];
    std::snprintf(name, sizeof(name), "human_r%u_v%u.bin", HUMAN_REVISION, MESH_VERSION);
    return Paths::local_data(L"builtin") / name;
}

std::filesystem::path BuiltinMeshes::human_texture_bin(const HumanTexture& p_texture)
{
    char name[64];
    std::snprintf(name, sizeof(name), "human_%s_r%u.bin", p_texture.name, p_texture.revision);
    return Paths::local_data(L"builtin") / name;
}

std::filesystem::path BuiltinMeshes::human_preview_bin()
{
    char name[48];
    std::snprintf(name, sizeof(name), "human_preview_r%u_s%u_v%u.bin", HUMAN_REVISION, HumanShapes::VERSION, MESH_VERSION);
    return Paths::local_data(L"builtin") / name;
}

static bool _preview_ready()
{
    AssetHeader ah{};
    return read_asset_header(BuiltinMeshes::human_preview_bin(), ah) && ah.type == AssetType::MESH && ah.version == MESH_VERSION && ah.guid == BuiltinMeshes::HUMAN_PREVIEW;
}

static bool _mesh_ready()
{
    AssetHeader ah{};
    return read_asset_header(BuiltinMeshes::human_bin(), ah) && ah.type == AssetType::MESH && ah.version == MESH_VERSION && ah.guid == BuiltinMeshes::HUMAN;
}

static bool _texture_ready(const HumanTexture& p_texture)
{
    AssetHeader ah{};
    return read_asset_header(BuiltinMeshes::human_texture_bin(p_texture), ah) && ah.type == AssetType::TEXTURE && ah.version == ASSET_VERSION && ah.guid == p_texture.guid;
}

static bool _cook_texture(const HumanTexture& p_texture)
{
    const EmbeddedResource::Blob blob = EmbeddedResource::load(p_texture.resource);
    if (!blob) {
        log_write("BuiltinMeshes: the human texture '%s' is missing from this build", p_texture.name);
        return false;
    }
    TextureCooker::Job job;
    job.content_bin = BuiltinMeshes::human_texture_bin(p_texture);
    job.source = std::filesystem::path(job.content_bin).replace_extension(".png");
    job.dst_texture_asset = std::filesystem::path(job.content_bin).replace_extension(".texture");
    job.guid = p_texture.guid;
    job.settings.usage = p_texture.usage;
    job.settings.quality = TextureQuality::NORMAL;
    std::error_code ec;
    std::filesystem::create_directories(job.content_bin.parent_path(), ec);
    if (write_file_atomic(job.source, blob.data, blob.size) && TextureCooker::_cook(job) == Error::OK) return true;
    log_write("BuiltinMeshes: human texture '%s' cook failed", p_texture.name);
    return false;
}

static bool _cook_human_mesh()
{
    const EmbeddedResource::Blob blob = EmbeddedResource::load(L"DEFAULT_HUMAN_GLB");
    if (!blob) {
        log_write("BuiltinMeshes: the default human is missing from this build");
        return false;
    }
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFileFromMemory(blob.data, blob.size, MeshCooker::import_flags(), "glb");
    if (!scene) {
        log_write("BuiltinMeshes: human read failed (%s)", importer.GetErrorString());
        return false;
    }

    MeshCooker::Job job;
    Skeleton skeleton;
    if (!SkeletonCooker::build(scene, job.settings, skeleton)) {
        log_write("BuiltinMeshes: human has no skeleton");
        return false;
    }
    job.source = "builtin://human";
    job.content_bin = BuiltinMeshes::human_bin();
    job.dst_mesh_asset = std::filesystem::path(job.content_bin).replace_extension(".mesh");
    job.guid = BuiltinMeshes::HUMAN;
    job.skeleton_data = &skeleton;
    if (MeshCooker::cook_scene(job, scene) != Error::OK) {
        log_write("BuiltinMeshes: human cook failed");
        return false;
    }
    return true;
}

bool BuiltinMeshes::human_ready()
{
    return _mesh_ready() && _preview_ready() && std::all_of(std::begin(HUMAN_TEXTURES), std::end(HUMAN_TEXTURES), _texture_ready);
}

bool BuiltinMeshes::cook_human()
{
    for (const HumanTexture& t : HUMAN_TEXTURES) if (!_texture_ready(t) && !_cook_texture(t)) return false;
    return (_mesh_ready() || _cook_human_mesh()) && (_preview_ready() || HumanShapes::get().build_preview());
}

BuiltinMeshes::State BuiltinMeshes::request_human()
{
    if (_human_state != State::IDLE) return _human_state;
    if (human_ready()) {
        _human_state = State::READY;
        return State::READY;
    }
    _human_state = State::COOKING;
    job_system().run_background_owned([] { _human_state = cook_human() ? State::READY : State::FAILED; }, nullptr, "Default Human");
    return State::COOKING;
}

}
