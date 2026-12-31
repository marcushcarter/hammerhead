#include <core/scene/relevance.h>
#include <algorithm>
#include <cfloat>

namespace hh {

void RelevanceView::add(const vec3& p_point)
{
    if (count < MAX_POINTS) points[count++] = p_point;
}

RelevanceView relevance_view(const Camera& p_camera)
{
    RelevanceView v;
    v.add(p_camera.position);
    return v;
}

float relevance_distance(const RelevanceView& p_view, const vec3& p_center, float p_radius)
{
    float best = FLT_MAX;
    for (uint32_t i = 0; i < p_view.count; i++) best = std::min(best, length(p_center - p_view.points[i]));
    return best == FLT_MAX ? 0.0f : std::max(best - p_radius, 0.0f);
}

}
