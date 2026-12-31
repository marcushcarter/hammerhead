#pragma once
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

struct FrameData;
struct RenderView;
struct StaticInstanceCache;
struct GeometryPool;

void sun_cascades_fit(RenderView& r_view);
void sun_near_field_bounds(FrameData& r_frame, const StaticInstanceCache& p_static, const GeometryPool& p_geometry);
vec3 sun_transmittance(float p_world_y, vec3 p_to_sun, float p_haze);

}
