#pragma once
#include <core/assets/guid.h>
#include <core/assets/texture.h>
#include <cstdint>
#include <filesystem>

namespace hh {

struct HumanTexture
{
    Guid guid;
    const wchar_t* resource;
    const char* name;
    TextureUsage usage;
    uint32_t revision;
};

struct BuiltinMeshes
{
    static constexpr Guid SPHERE = { 0x4C554D454E535048ull };
    static constexpr uint32_t SPHERE_REVISION = 1;
    static constexpr uint32_t SPHERE_SEGMENTS = 128;
    static constexpr uint32_t SPHERE_RINGS = 64;
    static constexpr float SPHERE_RADIUS = 0.5f;

    static std::filesystem::path sphere_bin();
    static bool ensure_sphere();

    enum class State : uint8_t { IDLE, COOKING, READY, FAILED };

    static constexpr Guid HUMAN = { 0x48554D414E000000ull };
    static constexpr uint32_t HUMAN_REVISION = 1;
    static constexpr Guid HUMAN_IRIS = { 0x48554D414E000100ull };
    static constexpr Guid HUMAN_FACE_MASK = { 0x48554D414E000101ull };
    static constexpr Guid HUMAN_TEETH_COLOR = { 0x48554D414E000102ull };
    static constexpr Guid HUMAN_TEETH_NORMAL = { 0x48554D414E000103ull };
    static constexpr Guid HUMAN_MOUTH_COLOR = { 0x48554D414E000104ull };
    static constexpr Guid HUMAN_MOUTH_NORMAL = { 0x48554D414E000105ull };
    static constexpr Guid HUMAN_MOUTH_LINING = { 0x48554D414E000106ull };
    static constexpr Guid HUMAN_PORES = { 0x48554D414E000107ull };
    static constexpr Guid HUMAN_SKIN_MAP = { 0x48554D414E000108ull };
    static constexpr Guid HUMAN_SKIN_NORMAL = { 0x48554D414E000109ull };

    static constexpr Guid HUMAN_IRIS_FINE = { 0x48554D414E00010Aull };
    static constexpr Guid HUMAN_IRIS_COARSE = { 0x48554D414E00010Bull };
    static constexpr Guid HUMAN_IRIS_RINGED = { 0x48554D414E00010Cull };
    static constexpr Guid HUMAN_IRISES[] = { HUMAN_IRIS, HUMAN_IRIS_FINE, HUMAN_IRIS_COARSE, HUMAN_IRIS_RINGED };

    static constexpr HumanTexture HUMAN_TEXTURES[] = {
        { HUMAN_IRIS, L"IRIS_PNG", "iris", TextureUsage::COLOR, 4 },
        { HUMAN_IRIS_FINE, L"IRIS_FINE_PNG", "iris_fine", TextureUsage::COLOR, 1 },
        { HUMAN_IRIS_COARSE, L"IRIS_COARSE_PNG", "iris_coarse", TextureUsage::COLOR, 1 },
        { HUMAN_IRIS_RINGED, L"IRIS_RINGED_PNG", "iris_ringed", TextureUsage::COLOR, 1 },
        { HUMAN_FACE_MASK, L"FACE_MASK_PNG", "face_mask", TextureUsage::LINEAR, 1 },
        { HUMAN_TEETH_COLOR, L"TEETH_COLOR_PNG", "teeth_color", TextureUsage::COLOR, 1 },
        { HUMAN_TEETH_NORMAL, L"TEETH_NORMAL_PNG", "teeth_normal", TextureUsage::NORMAL, 1 },
        { HUMAN_MOUTH_COLOR, L"MOUTH_COLOR_PNG", "mouth_color", TextureUsage::COLOR, 1 },
        { HUMAN_MOUTH_NORMAL, L"MOUTH_NORMAL_PNG", "mouth_normal", TextureUsage::NORMAL, 1 },
        { HUMAN_MOUTH_LINING, L"MOUTH_LINING_PNG", "mouth_lining", TextureUsage::COLOR, 1 },
        { HUMAN_PORES, L"PORES_PNG", "pores", TextureUsage::NORMAL, 1 },
        { HUMAN_SKIN_MAP, L"SKIN_MAP_PNG", "skin_map", TextureUsage::LINEAR, 1 },
        { HUMAN_SKIN_NORMAL, L"SKIN_NORMAL_PNG", "skin_normal", TextureUsage::NORMAL, 1 },
    };

    static std::filesystem::path human_bin();
    static constexpr Guid HUMAN_PREVIEW = { 0x48554D414E000200ull };

    static std::filesystem::path human_texture_bin(const HumanTexture& p_texture);
    static std::filesystem::path human_preview_bin();
    static bool human_ready();
    static bool cook_human();
    static State request_human();
};

}
