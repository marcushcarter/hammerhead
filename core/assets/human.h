#pragma once
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <array>
#include <iterator>
#include <cstdint>
#include <filesystem>
#include <glm/vec3.hpp>

namespace hh {

struct HumanPhenotype
{
    static constexpr float AGE_MIN = 25.0f;
    static constexpr float AGE_MAX = 90.0f;
    static constexpr float HEIGHT_MIN = 145.0f;
    static constexpr float HEIGHT_MAX = 210.0f;

    float gender = 0.5f;
    float age = 25.0f;
    float muscle = 0.5f;
    float weight = 0.5f;
    float height = 183.0f;
    float proportions = 0.6f;

    bool operator==(const HumanPhenotype&) const = default;
};

struct HumanBody
{
    struct Part {
        const char* key;
        const char* label;
        const char* group;
    };

    static constexpr Part PARTS[] = {
        { "neck_length", "Neck Length", "Torso" },
        { "neck_thickness", "Neck Girth", "Torso" },
        { "shoulders", "Shoulders", "Torso" },
        { "torso_length", "Torso Length", "Torso" },
        { "torso_depth", "Torso Depth", "Torso" },
        { "torso_taper", "Torso Taper", "Torso" },
        { "waist", "Waist", "Torso" },
        { "belly", "Belly", "Torso" },
        { "hips", "Hips", "Torso" },
        { "buttocks", "Buttocks", "Torso" },
        { "arm_length", "Arm Length", "Arms" },
        { "arm_thickness", "Arm Girth", "Arms" },
        { "hands", "Hands", "Arms" },
        { "leg_length", "Leg Length", "Legs" },
        { "thighs", "Thighs", "Legs" },
        { "calves", "Calves", "Legs" },
        { "feet", "Feet", "Legs" },
    };
    static constexpr size_t PART_COUNT = std::size(PARTS);

    float chest_size = 0.5f;
    float chest_firmness = 0.5f;
    std::array<float, PART_COUNT> parts{};

    bool operator==(const HumanBody&) const = default;
};

struct HumanAsset
{
    static constexpr const char* EXTENSION = ".human";
    static constexpr uint32_t BASE = 1;

    Guid guid;
    uint32_t base = BASE;
    HumanPhenotype phenotype;
    HumanBody body;
    glm::vec3 eye_color = glm::vec3(0.45f, 0.32f, 0.20f);

    bool operator==(const HumanAsset&) const = default;

    Error load(const std::filesystem::path& p_path);
    Error save(const std::filesystem::path& p_path) const;
};

}
