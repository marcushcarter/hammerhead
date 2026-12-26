#pragma once
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <cstdint>
#include <filesystem>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <string>
#include <vector>

namespace hh {

enum class ParticleShape : uint8_t { QUAD, BENT_QUAD, COUNT };
enum class ParticleFacing : uint8_t { FREE, CAMERA, COUNT };

const char* particle_shape_name(ParticleShape p_shape);
const char* particle_facing_name(ParticleFacing p_facing);

struct ParticleProgram;

struct ParticleCell
{
    glm::vec2 min = glm::vec2(0.0f);
    glm::vec2 max = glm::vec2(1.0f);

    bool operator==(const ParticleCell&) const = default;
};

struct ParticleAsset
{
    static constexpr const char* EXTENSION = ".particle";
    static constexpr float MIN_SIZE = 0.001f;
    static constexpr float MAX_SIZE = 10.0f;
    static constexpr float MAX_BEND_DEG = 180.0f;
    static constexpr uint32_t MAX_SEGMENTS = 8;
    static constexpr size_t MAX_CELLS = 64;
    static constexpr float MIN_CELL = 0.01f;

    Guid guid;
    ParticleShape shape = ParticleShape::BENT_QUAD;
    ParticleFacing facing = ParticleFacing::FREE;
    glm::vec2 size = glm::vec2(0.07f, 0.11f);
    glm::vec2 bend = glm::vec2(15.0f, 60.0f);
    uint32_t segments = 4;
    glm::vec3 tint_a = glm::vec3(1.0f);
    glm::vec3 tint_b = glm::vec3(0.85f, 0.72f, 0.62f);
    Guid material;
    std::string code;
    float atlas_aspect = 1.0f;
    std::vector<ParticleCell> cells;

    void sanitize();
    Error load(const std::filesystem::path& p_path);
    Error save(const std::filesystem::path& p_path) const;
    Error load_cooked(const std::filesystem::path& p_path, ParticleProgram& r_program);
    Error save_cooked(const std::filesystem::path& p_path, const ParticleProgram& p_program) const;
    bool cooked_current(const std::filesystem::path& p_path, const ParticleProgram& p_program) const;

    bool operator==(const ParticleAsset&) const = default;
};

}
