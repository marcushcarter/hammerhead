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

struct HumanEyes
{
    static constexpr uint32_t PATTERN_COUNT = 4;
    static constexpr float IRIS_MIN = 0.8f;
    static constexpr float IRIS_MAX = 1.2f;
    static constexpr float PUPIL_MIN = 0.12f;
    static constexpr float PUPIL_MAX = 0.65f;

    uint32_t pattern = 0;
    glm::vec3 inner_color = glm::vec3(0.45f, 0.32f, 0.20f);
    glm::vec3 outer_color = glm::vec3(0.45f, 0.32f, 0.20f);
    float blend = 0.5f;
    float iris_size = 1.0f;
    float ring = 0.35f;
    float ring_softness = 0.4f;
    float pupil_size = 0.28f;
    glm::vec3 white_color = glm::vec3(1.0f);
    float veins = 0.85f;

    bool operator==(const HumanEyes&) const = default;

    bool same_iris(const HumanEyes& p_other) const
    {
        return pattern == p_other.pattern && inner_color == p_other.inner_color && outer_color == p_other.outer_color && blend == p_other.blend
            && iris_size == p_other.iris_size && ring == p_other.ring && ring_softness == p_other.ring_softness;
    }

    void set_iris(const HumanEyes& p_other)
    {
        const HumanEyes own = *this;
        *this = p_other;
        pupil_size = own.pupil_size;
        white_color = own.white_color;
        veins = own.veins;
    }
};

struct HumanAsset
{
    static constexpr const char* EXTENSION = ".human";
    static constexpr uint32_t BASE = 1;

    Guid guid;
    uint32_t base = BASE;
    HumanPhenotype phenotype;
    HumanBody body;
    HumanEyes eyes;

    bool operator==(const HumanAsset&) const = default;

    Error load(const std::filesystem::path& p_path);
    Error save(const std::filesystem::path& p_path) const;
};

}
