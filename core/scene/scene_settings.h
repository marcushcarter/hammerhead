#pragma once
#include <glm/glm.hpp>
#include <core/assets/guid.h>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace hh {

using namespace glm;

struct EnvironmentSettings
{
    static constexpr float SUN_ANGULAR_RADIUS = 0.0046525f;
    static constexpr float MOON_ANGULAR_RADIUS = 0.0045f;
    static constexpr float MOON_FULL_RATIO = 2.5e-6f;
    static constexpr float MOON_PHASE_POWER = 3.0f;
    static constexpr float MOON_SWITCH_SIN = -0.05f;
    static constexpr float TWO_PI = 6.28318530718f;

    bool plain_materials = false;
    bool reflections = true;

    float time_of_day = 16.0f;
    float latitude = 35.0f;
    float sun_heading = 0.0f;
    float sun_intensity = 10.0f;
    float haze = 1.0f;
    float moon_phase = 0.5f;
    float day_cycle_speed = 0.1f;

    float wind_heading = 0.0f;
    float wind_speed = 4.0f;
    float gust_size = 25.0f;
    float gust_strength = 0.6f;

    float exposure_compensation = 0.0f;
    float exposure_adapt_range = 1.0f;
    float night_exposure = -1.0f;
    float exposure_speed = 1.5f;

    vec3 _body_direction(float p_hour_angle) const
    {
        const float lat = radians(latitude);
        const vec3 s = vec3(-sin(p_hour_angle), cos(p_hour_angle) * cos(lat), cos(p_hour_angle) * sin(lat));
        const float a = radians(sun_heading);
        const vec3 r = vec3(s.x * cos(a) + s.z * sin(a), s.y, -s.x * sin(a) + s.z * cos(a));
        return -normalize(r);
    }

    float _hour_angle() const { return (time_of_day - 12.0f) / 24.0f * TWO_PI; }

    mat3 star_frame() const
    {
        const float lat = radians(latitude);
        const float a = radians(sun_heading);
        const vec3 east = vec3(-cos(a), 0.0f, sin(a));
        const vec3 up = vec3(sin(a) * sin(lat), cos(lat), cos(a) * sin(lat));
        const vec3 pole = normalize(cross(east, up));
        const float h = _hour_angle();
        const vec3 x = up * cos(h) + east * sin(h);
        const vec3 y = cross(pole, x);
        return transpose(mat3(x, y, pole));
    }

    vec3 sun_direction() const { return _body_direction(_hour_angle()); }
    vec3 moon_direction() const { return _body_direction(_hour_angle() - moon_phase * TWO_PI); }

    float moon_illumination() const
    {
        const float lit = 0.5f * (1.0f - dot(sun_direction(), moon_direction()));
        return MOON_FULL_RATIO * std::pow(std::clamp(lit, 0.0f, 1.0f), MOON_PHASE_POWER);
    }

    bool moon_casts() const { return -sun_direction().y < MOON_SWITCH_SIN; }
    vec3 light_direction() const { return moon_casts() ? moon_direction() : sun_direction(); }

    vec3 wind() const
    {
        const float a = radians(wind_heading);
        return vec3(sin(a), 0.0f, cos(a)) * std::max(wind_speed, 0.0f);
    }

    bool operator==(const EnvironmentSettings&) const = default;
};

struct WindScroll
{
    static constexpr uint32_t GUSTS_PER_TILE = 4;
    static constexpr float SMALL_GUST_SCALE = 0.29f;
    static constexpr float SMALL_GUST_SPEED = 1.3f;
    static constexpr float MIN_GUST_SIZE = 1.0f;

    vec4 offset = vec4(0.0f);

    static vec2 inv_tile(const EnvironmentSettings& p_env)
    {
        const float tile = std::max(p_env.gust_size, MIN_GUST_SIZE) * (float)GUSTS_PER_TILE;
        return vec2(1.0f / tile, 1.0f / (tile * SMALL_GUST_SCALE));
    }

    void advance(const EnvironmentSettings& p_env, float p_dt)
    {
        const vec3 wind = p_env.wind();
        const vec2 move = vec2(wind.x, wind.z) * p_dt;
        const vec2 scale = inv_tile(p_env);
        offset = fract(offset + vec4(move * scale.x, move * scale.y * SMALL_GUST_SPEED));
    }
};

struct PhysicsSettings
{
    float gravity = 9.81f;

    bool operator==(const PhysicsSettings&) const = default;
};

struct TerrainSettings
{
    float spacing = 1.0f;
    float height_min = 0.0f;
    float height_max = 512.0f;
    uint32_t size = 1025;
    float base_height = 0.0f;
    uint32_t revision = 0;

    bool operator==(const TerrainSettings&) const = default;
};

}
