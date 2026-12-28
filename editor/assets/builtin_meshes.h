#pragma once
#include <core/assets/guid.h>
#include <cstdint>
#include <filesystem>

namespace hh {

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
    static constexpr uint32_t HUMAN_IRIS_REVISION = 1;

    static std::filesystem::path human_bin();
    static constexpr Guid HUMAN_PREVIEW = { 0x48554D414E000200ull };

    static std::filesystem::path human_iris_bin();
    static std::filesystem::path human_preview_bin();
    static bool human_ready();
    static bool cook_human();
    static State request_human();
};

}
