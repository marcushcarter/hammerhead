#ifndef SUN_PARTICLE_PUSH_GLSL
#define SUN_PARTICLE_PUSH_GLSL

#include "geometry/geometry.glsl"
#include "simulation/particles/particle_draw.glsl"
#include "shadows/sun_particle_common.glsl"

layout(push_constant, scalar) uniform Push {
    GeometryBuffer geometry;
    SunParticleBuffer list;
    ParticleCellBuffer cells;
    uint material;
    uint sampler_index;
    float mip_bias;
    float segment_step;
} pc;

#endif
