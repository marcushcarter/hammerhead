#pragma once
#include <core/scene/scene_settings.h>

namespace hh {

inline EnvironmentSettings preview_environment(float p_camera_yaw)
{
    static constexpr float SUN_ELEVATION_DEG = 34.0f;
    static constexpr float SUN_LEFT_DEG = 51.4f;
    EnvironmentSettings env;
    env.time_of_day = 12.0f;
    env.latitude = 90.0f - SUN_ELEVATION_DEG;
    env.sun_heading = degrees(p_camera_yaw) - SUN_LEFT_DEG;
    env.exposure_adapt_range = 0.0f;
    return env;
}

}
