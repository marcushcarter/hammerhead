#pragma once
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <cstdint>
#include <filesystem>
#include <glm/vec3.hpp>

namespace hh {

struct HumanAsset
{
    static constexpr const char* EXTENSION = ".human";
    static constexpr uint32_t BASE = 1;

    Guid guid;
    uint32_t base = BASE;
    glm::vec3 eye_color = glm::vec3(0.45f, 0.32f, 0.20f);

    bool operator==(const HumanAsset&) const = default;

    Error load(const std::filesystem::path& p_path);
    Error save(const std::filesystem::path& p_path) const;
};

}
