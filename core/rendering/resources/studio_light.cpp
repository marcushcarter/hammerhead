#include <core/rendering/resources/studio_light.h>
#include <core/io/embedded_resource.h>
#include <cmath>
#include <cstring>

namespace hh {

static constexpr float KEY_YAW = -38.0f;
static constexpr float KEY_PITCH = 32.0f;
static constexpr float KEY_ANGULAR_RADIUS = 0.00465f;
static constexpr vec3 KEY_COLOR = vec3(1.0f, 0.945f, 0.885f) * 4.6f;
static constexpr float RIM_YAW = 148.0f;
static constexpr float RIM_PITCH = 24.0f;
static constexpr vec3 RIM_COLOR = vec3(0.86f, 0.95f, 1.0f) * 4.0f;

static constexpr float PORTRAIT_YAW = -52.0f;
static constexpr float PORTRAIT_PITCH = 30.0f;
static constexpr float PORTRAIT_ANGULAR_RADIUS = 0.2f;
static constexpr vec3 PORTRAIT_COLOR = vec3(1.0f, 0.945f, 0.885f) * 7.0f;
static constexpr float PORTRAIT_RIM = 0.3f;
static constexpr float PORTRAIT_FILL = 0.16f;

struct StudioHeader
{
    uint32_t background_size;
    uint32_t specular_size;
    uint32_t specular_mips;
    uint32_t reserved;
};

static vec3 _to_light(float p_yaw, float p_pitch)
{
    const float yaw = radians(p_yaw);
    const float pitch = radians(p_pitch);
    return vec3(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch));
}

Error StudioLight::_load(drivers::DeviceDriverVulkan& r_dd)
{
    using enum Error;
    const EmbeddedResource::Blob blob = EmbeddedResource::load(L"GLASSHOUSE_BIN");
    ERR_FAIL_COND_V_MSG(!blob || blob.size < sizeof(StudioHeader) + sizeof(harmonics), FAILED, "StudioLight: the studio light data is missing.");

    const uint8_t* data = static_cast<const uint8_t*>(blob.data);
    StudioHeader header;
    std::memcpy(&header, data, sizeof(header));
    std::memcpy(harmonics, data + sizeof(header), sizeof(harmonics));
    const size_t background_bytes = (size_t)header.background_size * header.background_size * sizeof(uint32_t);
    size_t specular_bytes = 0;
    for (uint32_t m = 0; m < header.specular_mips; m++) specular_bytes += (size_t)(header.specular_size >> m) * (header.specular_size >> m) * sizeof(uint32_t);
    const size_t offset = sizeof(header) + sizeof(harmonics);
    ERR_FAIL_COND_V_MSG(blob.size != offset + background_bytes + specular_bytes, FAILED, "StudioLight: the studio light data has the wrong size.");

    drivers::DeviceDriverVulkan::SamplerCreateInfo ci{};
    ci.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    ci.name = "studio_light";
    sampler = r_dd.sampler_create(ci);
    ERR_FAIL_COND_V(!sampler.sampler, FAILED);
    background = r_dd.image_create_texture_mips(VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, header.background_size, header.background_size, 1, data + offset, background_bytes, "studio_background");
    ERR_FAIL_COND_V(!background.image, FAILED);
    specular = r_dd.image_create_texture_mips(VK_FORMAT_E5B9G9R9_UFLOAT_PACK32, header.specular_size, header.specular_size, header.specular_mips, data + offset + background_bytes, specular_bytes, "studio_specular");
    ERR_FAIL_COND_V(!specular.image, FAILED);
    return OK;
}

bool StudioLight::ready(drivers::DeviceDriverVulkan& r_dd)
{
    if (_loaded || _failed) return _loaded;
    _loaded = _load(r_dd) == Error::OK;
    if (!_loaded) {
        shutdown(r_dd);
        _failed = true;
    }
    return _loaded;
}

void StudioLight::shutdown(drivers::DeviceDriverVulkan& r_dd)
{
    if (background.image) r_dd.image_free(background);
    if (specular.image) r_dd.image_free(specular);
    if (sampler.sampler) r_dd.sampler_free(sampler);
    background = {};
    specular = {};
    sampler = {};
    _loaded = false;
    _failed = false;
}

void StudioLight::apply(DirectLight& r_light, bool p_portrait) const
{
    r_light.direction = p_portrait ? -_to_light(PORTRAIT_YAW, PORTRAIT_PITCH) : -_to_light(KEY_YAW, KEY_PITCH);
    r_light.angular_radius = p_portrait ? PORTRAIT_ANGULAR_RADIUS : KEY_ANGULAR_RADIUS;
    r_light.illuminance = p_portrait ? PORTRAIT_COLOR : KEY_COLOR;
    r_light.studio_fill = p_portrait ? PORTRAIT_FILL : 1.0f;
    r_light.light_scale = 1.0f;
    r_light.studio = 1;
    r_light.studio_background = background.bindless_sampled;
    r_light.studio_specular = specular.bindless_sampled;
    r_light.studio_sampler = sampler.bindless_sampler;
    r_light.rim_direction = -_to_light(RIM_YAW, RIM_PITCH);
    r_light.rim_illuminance = p_portrait ? RIM_COLOR * PORTRAIT_RIM : RIM_COLOR;
    for (uint32_t i = 0; i < STUDIO_HARMONICS; i++) r_light.studio_harmonics[i] = harmonics[i] * r_light.studio_fill;
}

}
