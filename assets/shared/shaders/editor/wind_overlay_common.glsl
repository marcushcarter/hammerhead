#ifndef WIND_OVERLAY_COMMON_GLSL
#define WIND_OVERLAY_COMMON_GLSL

#include "common/camera.glsl"
#include "common/terrain.glsl"
#include "common/wind.glsl"

layout(push_constant, scalar) uniform Push {
    CameraBuffer camera;
    WindBuffer wind;
    TerrainBuffer terrain;
    uvec2 out_size;
    uvec2 depth_size;
    uint depth_index;
    uint grid;
    uint has_terrain;
} pc;

const float ARROW_HALF_WIDTH_PX = 1.0;
const float ARROW_AA_PX = 1.0;

#endif
