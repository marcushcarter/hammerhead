#pragma once

namespace hh {

struct ParticleTest
{
    bool simulate = false;
    float rate = 30.0f;
    float lifetime = 20.0f;
    float height = 4.0f;
    float radius = 3.0f;
    float wind_heading = 90.0f;
    float wind_speed = 2.0f;
    float gust_strength = 0.6f;
    bool ground = true;
    bool rock = true;
};

}
