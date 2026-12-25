#include <core/rendering/resources/wind_noise.h>
#include <core/scene/scene_settings.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace hh {

static vec2 _gradient(uint32_t p_x, uint32_t p_y, uint32_t p_octave)
{
    uint32_t h = p_x * 0x8da6b343u ^ p_y * 0xd8163841u ^ (p_octave + 1u) * 0xcb1ab31fu;
    h = (h ^ (h >> 16)) * 0x45d9f3bu;
    h = (h ^ (h >> 16)) * 0x45d9f3bu;
    h ^= h >> 16;
    const float angle = (float)(h >> 8) / 16777216.0f * EnvironmentSettings::TWO_PI;
    return vec2(std::cos(angle), std::sin(angle));
}

static float _perlin(float p_x, float p_y, uint32_t p_cells, uint32_t p_octave)
{
    const uint32_t cx = (uint32_t)p_x;
    const uint32_t cy = (uint32_t)p_y;
    const float fx = p_x - (float)cx;
    const float fy = p_y - (float)cy;
    const auto corner = [&](uint32_t p_i, uint32_t p_j) {
        const vec2 g = _gradient((cx + p_i) % p_cells, (cy + p_j) % p_cells, p_octave);
        return g.x * (fx - (float)p_i) + g.y * (fy - (float)p_j);
    };
    const auto ease = [](float p_t) { return p_t * p_t * p_t * (p_t * (p_t * 6.0f - 15.0f) + 10.0f); };
    const float u = ease(fx);
    const float v = ease(fy);
    return std::lerp(std::lerp(corner(0, 0), corner(1, 0), u), std::lerp(corner(0, 1), corner(1, 1), u), v);
}

Error WindNoise::initialize(drivers::DeviceDriverVulkan& r_dd)
{
    std::vector<float> values((size_t)SIZE * SIZE);
    float lo = 0.0f;
    float hi = 0.0f;
    for (uint32_t y = 0; y < SIZE; y++) {
        for (uint32_t x = 0; x < SIZE; x++) {
            float sum = 0.0f;
            float weight = 1.0f;
            for (uint32_t o = 0; o < OCTAVES; o++) {
                const uint32_t cells = WindScroll::GUSTS_PER_TILE << o;
                const float scale = (float)cells / (float)SIZE;
                sum += _perlin(((float)x + 0.5f) * scale, ((float)y + 0.5f) * scale, cells, o) * weight;
                weight *= 0.5f;
            }
            values[(size_t)y * SIZE + x] = sum;
            lo = std::min(lo, sum);
            hi = std::max(hi, sum);
        }
    }
    std::vector<uint8_t> texels(values.size());
    const float range = 255.0f / std::max(hi - lo, 1e-6f);
    for (size_t i = 0; i < values.size(); i++) texels[i] = (uint8_t)((values[i] - lo) * range + 0.5f);

    drivers::DeviceDriverVulkan::SamplerCreateInfo ci{};
    ci.name = "wind_noise";
    sampler = r_dd.sampler_create(ci);
    ERR_FAIL_COND_V(!sampler.sampler, Error::FAILED);
    image = r_dd.image_create_texture_mips(VK_FORMAT_R8_UNORM, SIZE, SIZE, 1, texels.data(), texels.size(), "wind_noise");
    ERR_FAIL_COND_V(!image.image, Error::FAILED);
    return Error::OK;
}

void WindNoise::shutdown(drivers::DeviceDriverVulkan& r_dd)
{
    if (image.image) r_dd.image_free(image);
    if (sampler.sampler) r_dd.sampler_free(sampler);
    image = {};
    sampler = {};
}

}
