#pragma once
#include <core/assets/mesh.h>
#include <filesystem>
#include <vector>

namespace hh {

struct DebugDraw;

struct HumanFacePoints
{
    static constexpr float MATCH_NORMAL_WEIGHT = 0.002f;
    static constexpr float MATCH_MAX_DISTANCE = 0.005f;
    static constexpr float POINT_RADIUS_PX = 2.5f;

    struct Move {
        uint32_t morph = 0;
        vec3 offset = vec3(0.0f);
    };

    struct Point {
        vec3 position = vec3(0.0f);
        SkinVertex skin{};
        std::vector<Move> moves;
    };

    std::vector<Point> points;

    static const HumanFacePoints& shared();
    bool load(const std::filesystem::path& p_bin);
    std::vector<vec3> positions(const std::vector<mat4>& p_skin, const std::vector<float>& p_morphs) const;
    void draw(DebugDraw& r_draw, const std::vector<mat4>& p_skin, const std::vector<float>& p_morphs) const;
};

}
