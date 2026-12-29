#ifndef RANDOM_GLSL
#define RANDOM_GLSL

uint g_random = 0u;
uint g_pixel = 0u;
uint g_sample = 0u;
uint g_dimension = 0u;

uint hash(uint p_v) {
    uint v = p_v * 747796405u + 2891336453u;
    v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (v >> 22u) ^ v;
}

float random_loose() {
    g_random = hash(g_random);
    return float(g_random >> 8u) * (1.0 / 16777216.0);
}

uint scramble(uint p_v, uint p_seed) {
    uint x = bitfieldReverse(p_v);
    x ^= x * 0x3d20adeau;
    x += p_seed;
    x *= (p_seed >> 16u) | 1u;
    x ^= x * 0x05526c56u;
    x ^= x * 0x53a22864u;
    return bitfieldReverse(x);
}

vec2 random2() {
    const uint seed = hash(g_pixel + hash(g_dimension++));
    const uint index = scramble(g_sample, seed);
    uint y = 0u;
    for (uint i = index, v = 1u << 31u; i != 0u; i >>= 1u, v ^= v >> 1u) if ((i & 1u) != 0u) y ^= v;
    const uvec2 bits = uvec2(scramble(bitfieldReverse(index), hash(seed ^ 0x9e3779b9u)), scramble(y, hash(seed ^ 0x7f4a7c15u)));
    return vec2(bits >> 8u) * (1.0 / 16777216.0);
}

#endif
