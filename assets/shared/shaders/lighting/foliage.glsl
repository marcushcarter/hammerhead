#ifndef FOLIAGE_GLSL
#define FOLIAGE_GLSL

#include "common/constants.glsl"

const float FOLIAGE_WRAP = 0.5;
const float FOLIAGE_FORWARD = 2.0;

float foliage_transmit(float p_n_dot_l, float p_v_dot_l) {
    const float wrap = clamp((FOLIAGE_WRAP - p_n_dot_l) / ((1.0 + FOLIAGE_WRAP) * (1.0 + FOLIAGE_WRAP)), 0.0, 1.0);
    const float forward = clamp(-p_v_dot_l, 0.0, 1.0);
    const float forward2 = forward * forward;
    return wrap * (1.0 + FOLIAGE_FORWARD * forward2 * forward2) / PI;
}

#endif
