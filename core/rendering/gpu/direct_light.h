#pragma once
#include <cstdint>
#include <glm/glm.hpp>

namespace hh {

using namespace glm;

static constexpr uint32_t SUN_CASCADE_COUNT = 6;
static constexpr uint32_t SUN_NEAR_FIELD = 0;
static constexpr uint32_t SUN_DYNAMIC0 = 1;
static constexpr uint32_t SUN_DYNAMIC1 = 2;
static constexpr uint32_t SUN_STATIC0 = 3;
static constexpr uint32_t SUN_STATIC1 = 4;
static constexpr uint32_t SUN_TERRAIN = 5;
static constexpr uint32_t SUN_DYNAMIC_COUNT = 2;
static constexpr uint32_t SUN_SHADOW_NONE = 0xFFFFFFFFu;
static constexpr uint32_t SUN_CASCADE_MAX_MESHLETS = 128u * 1024;
static constexpr uint32_t SUN_CASCADE_MAX_PLANES = 16;
static constexpr uint32_t SUN_RECEIVER_SIZE = 128;
static constexpr uint32_t SUN_RECEIVER_LEVELS = 8;
static constexpr uint32_t SUN_RECEIVER_CELLS = (SUN_RECEIVER_SIZE * SUN_RECEIVER_SIZE * 4 - 1) / 3;

static constexpr uint32_t STUDIO_HARMONICS = 9;

struct DirectLight
{
    vec3 direction;
    float angular_radius;
    vec3 illuminance;
    uint32_t sky_sampler = UINT32_MAX;
    mat4 cascade_view_proj[SUN_CASCADE_COUNT] = { mat4(1.0f), mat4(1.0f), mat4(1.0f), mat4(1.0f), mat4(1.0f), mat4(1.0f) };
    vec4 cascade_params[SUN_CASCADE_COUNT] = {};
    vec4 cascade_planes[SUN_CASCADE_COUNT][SUN_CASCADE_MAX_PLANES] = {};
    uint32_t cascade_plane_count[SUN_CASCADE_COUNT] = {};
    uint32_t _pad_planes[2] = {};
    vec3 sun_toa = vec3(0.0f);
    float camera_radius = 0.0f;
    uint32_t transmittance_lut = UINT32_MAX;
    uint32_t multi_scatter_lut = UINT32_MAX;
    uint32_t sky_view_lut = UINT32_MAX;
    uint32_t aerial_lut = UINT32_MAX;
    uint32_t ambient_lut = UINT32_MAX;
    float haze = 1.0f;
    uint32_t sky_specular_lut = UINT32_MAX;
    float _pad_sky = 0.0f;
    vec3 sky_sun_direction = vec3(0.0f, -1.0f, 0.0f);
    float sun_disk_radius = 0.0f;
    vec3 moon_direction = vec3(0.0f, -1.0f, 0.0f);
    float moon_disk_radius = 0.0f;
    vec3 moon_toa = vec3(0.0f);
    float light_scale = 1.0f;
    vec4 star_frame[3] = { vec4(1.0f, 0.0f, 0.0f, 0.0f), vec4(0.0f, 1.0f, 0.0f, 0.0f), vec4(0.0f, 0.0f, 1.0f, 0.0f) };
    uint32_t studio = 0;
    uint32_t studio_background = UINT32_MAX;
    uint32_t studio_specular = UINT32_MAX;
    uint32_t studio_sampler = UINT32_MAX;
    vec3 rim_direction = vec3(0.0f, -1.0f, 0.0f);
    float _pad_rim = 0.0f;
    vec3 rim_illuminance = vec3(0.0f);
    float sky_hidden = 0.0f;
    vec4 studio_harmonics[STUDIO_HARMONICS] = {};
};

static_assert(sizeof(DirectLight) == 2416, "DirectLight layout changed");

struct SunShadowMapsGpu
{
    uint32_t index[SUN_CASCADE_COUNT];
    uint32_t sampler_index;
    uint32_t _pad;
};

}
