#version 460

#include "lighting/sun_particle_push.glsl"
#include "lighting/sun_cascade_alpha.glsl"

layout(location = 0) in vec2 v_uv;

void main() {
    if (sun_cascade_alpha_clipped(pc.material, v_uv)) discard;
}
