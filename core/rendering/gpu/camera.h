#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

struct CameraUniform
{
    mat4 prev_view_proj;
    mat4 curr_view_proj;
    vec4 position;
    vec4 frustum_planes[6];
    float near_z;
    float far_z;
    float tan_half_fov_y;
    float pre_exposure;
    mat4 inv_view_proj;
    vec4 jitter;
    uint64_t skins;
    uint64_t joints;
    uint64_t skin_cache;
    uint32_t alpha_dither = 0;
    uint32_t _pad_dither = 0;
    vec4 ray_base;
    vec4 ray_dx;
    vec4 ray_dy;
};

}
