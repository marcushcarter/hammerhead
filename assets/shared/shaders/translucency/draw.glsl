#ifndef TRANSLUCENCY_DRAW_GLSL
#define TRANSLUCENCY_DRAW_GLSL

#include "translucency/common.glsl"

layout(push_constant, scalar) uniform Push {
    CameraBuffer camera;
    GeometryBuffer geometry;
    TranslucentInstanceBuffer items;
    TranslucencyListBuffer list;
    TranslucencyMaterialBuffer materials;
    DirectLightBuffer direct_light;
    uvec2 shadows;
    uint sampler_index;
    uint depth_index;
    uint bin;
    uint dev;
    uint reflections;
} pc;

#endif
