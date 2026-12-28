#pragma once
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <cstdint>
#include <filesystem>

namespace hh {

struct HumanAsset
{
    static constexpr const char* EXTENSION = ".human";
    static constexpr uint32_t BASE = 1;

    Guid guid;
    uint32_t base = BASE;

    Error load(const std::filesystem::path& p_path);
    Error save(const std::filesystem::path& p_path) const;
};

}
