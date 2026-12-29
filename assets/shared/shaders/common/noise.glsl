#ifndef NOISE_GLSL
#define NOISE_GLSL

float interleaved_noise(vec2 p_pixel) {
    return fract(52.9829189 * fract(dot(p_pixel, vec2(0.06711056, 0.00583715))));
}

#endif
