#pragma once
#include <core/scene/camera.h>
#include <glm/glm.hpp>
#include <cstdint>

namespace hh {

using namespace glm;

struct RelevanceView
{
    static constexpr uint32_t MAX_POINTS = 2;

    vec3 points[MAX_POINTS] = {};
    uint32_t count = 0;

    void add(const vec3& p_point);
};

RelevanceView relevance_view(const Camera& p_camera);
float relevance_distance(const RelevanceView& p_view, const vec3& p_center, float p_radius);

}
