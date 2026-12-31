#pragma once
#include <core/assets/mesh.h>
#include <core/assets/skeleton.h>
#include <editor/assets/import/collision_cooker.h>
#include <core/base/error.h>
#include <glm/glm.hpp>
#include <filesystem>
#include <string>
#include <vector>
#include <cstdint>
#include <editor/assets/import/asset_import_tracker.h>
#include <assimp/ProgressHandler.hpp>

struct aiScene;

namespace hh {

struct EditorContext;

bool mesh_node_is_proxy(const char* p_name);

using namespace glm;

struct Project;
struct EditorContext;

struct AssimpImportProgress : Assimp::ProgressHandler
{
    ImportStep step;

    bool Update(float p_percentage) override {
        if (p_percentage >= 0.0f) step.report(p_percentage);
        return !step.cancelled();
    }
};

struct MeshCooker
{
    static constexpr float GATHER_SHARE = 0.1f;
    static constexpr float BUILD_END = 0.45f;
    static constexpr float SDF_END = 0.97f;
    static constexpr float SDF_MIN_RADIUS = 0.3f;
    static constexpr uint32_t MESHLET_VERTS = 64;
    static constexpr uint32_t MESHLET_TRIS = 64;

    struct CookSettings {
        vec3 translation = vec3(0.0f);
        vec3 rotation = vec3(0.0f);
        float scale = 1.0f;
        bool generate_materials = true;
        CollisionSettings collision;
    };

    struct HairMask {
        std::filesystem::path image;
        uint32_t channel = 3;
        float cutoff = 0.5f;
        bool strips = false;
    };

    struct Job {
        std::filesystem::path source;
        std::filesystem::path dst_mesh_asset;
        std::filesystem::path content_bin;
        Guid guid;
        CookSettings settings;
        const Skeleton* skeleton_data = nullptr;
        std::vector<uint8_t> collision;
        std::vector<Guid> materials;
        std::vector<uint8_t> hair_slots;
        std::vector<HairMask> hair_masks;
        ImportStep step;
    };

    static unsigned import_flags();
    static mat4 import_matrix(const CookSettings& p_settings);
    static bool load_settings(const std::filesystem::path& p_mesh_asset, CookSettings& r_settings, std::filesystem::path& r_source);
    static std::vector<uint32_t> material_slots(const aiScene* p_scene);
    static Error cook_scene(const Job& p_job, const aiScene* p_scene);
};

}
