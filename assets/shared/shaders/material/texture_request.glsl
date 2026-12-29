#ifndef TEXTURE_REQUEST_GLSL
#define TEXTURE_REQUEST_GLSL

const float TEXTURE_REQUEST_ANISOTROPY = 8.0;
const float TEXTURE_REQUEST_MAX = 65536.0;

bool texture_request_pixel(uvec2 p_pixel, uint p_frame) {
    const uint k = (p_frame * 37u) & 63u;
    return all(equal(p_pixel & 7u, uvec2(k & 7u, k >> 3u)));
}

void texture_request(GeometryBuffer p_geometry, uint p_tex, ivec2 p_size, vec2 p_dx, vec2 p_dy) {
    const vec2 shape = vec2(p_size) / float(max(p_size.x, p_size.y));
    const float x = length(p_dx * shape);
    const float y = length(p_dy * shape);
    const float footprint = max(min(x, y), max(x, y) / TEXTURE_REQUEST_ANISOTROPY);
    atomicMax(p_geometry.texture_requests.data[p_tex], uint(clamp(1.0 / max(footprint, 1e-8), 1.0, TEXTURE_REQUEST_MAX)));
}

#endif
