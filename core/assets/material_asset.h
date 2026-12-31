#pragma once
#include <core/assets/asset_common.h>
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <cstdint>
#include <filesystem>
#include <glm/vec3.hpp>
#include <string>
#include <type_traits>

namespace hh {

enum class AlphaMode : uint8_t { NONE, MASKED, BLEND };

enum class ShadingModel : uint8_t { DEFAULT_LIT, UNLIT, EYE, HAIR, SKIN, FOLIAGE, COUNT };

const char* alpha_mode_name(AlphaMode p_mode);
AlphaMode alpha_mode_from_name(const std::string& p_name, AlphaMode p_fallback);
const char* shading_model_name(ShadingModel p_model);
ShadingModel shading_model_from_name(const std::string& p_name, ShadingModel p_fallback);

static constexpr glm::vec3 DEFAULT_HAIR_COLOR = glm::vec3(0.235f, 0.18f, 0.14f);
static constexpr glm::vec3 DEFAULT_BLUSH_COLOR = glm::vec3(1.0f, 0.58f, 0.55f);
static constexpr glm::vec3 DEFAULT_BACKLIGHT_COLOR = glm::vec3(1.0f, 1.0f, 0.55f);

struct MaterialParams
{
    AlphaMode alpha_mode = AlphaMode::NONE;
    bool two_sided = false;
    TextureChannel mask_channel = TextureChannel::A;
    Guid mask_texture;
    float alpha_cutoff = 0.5f;
    glm::vec3 color = glm::vec3(1.0f);
    float opacity = 1.0f;
    ShadingModel shading_model = ShadingModel::DEFAULT_LIT;
    Guid base_color_texture;

    glm::vec3 iris_color = glm::vec3(1.0f);
    float iris_center_u = 0.5f;
    float iris_center_v = 0.5f;
    float iris_radius = 0.23f;
    float iris_depth = 0.45f;
    float pupil_size = 0.28f;
    float cornea_roughness = 0.05f;
    float sclera_roughness = 0.16f;
    float iris_caustic = 1.0f;
    float lid_shadow = 1.0f;
    float vein_softness = 0.45f;
    float corner_redness = 1.0f;
    float wetness = 0.4f;
    float cornea_bulge = 0.0f;
    glm::vec3 iris_inner_color = glm::vec3(1.0f);
    float iris_blend = 0.0f;
    float iris_size = 1.0f;
    float iris_ring = 0.35f;
    float iris_ring_softness = 0.4f;

    Guid flow_texture;
    Guid anisotropy_texture;
    float anisotropy = 1.0f;
    float strand_variation = 1.0f;
    float root_darkening = 1.0f;
    float hair_specular = 1.0f;
    float hair_backlight = 1.0f;
    bool hair_strips = false;

    float scatter_radius = 8.5f;
    float translucency = 1.0f;
    glm::vec3 blush_color = DEFAULT_BLUSH_COLOR;
    float blush = 1.0f;
    Guid face_mask_texture;
    Guid wrinkle_texture;
    float wrinkle_scale = 1.0f;
    Guid pore_texture;
    float pore_scale = 1.0f;
    float pore_tiles = 8.0f;
    Guid skin_texture;
    float skin_variation = 1.0f;
    float oiliness = 1.0f;
    float melanin = 0.0f;
    float redness = 0.0f;

    glm::vec3 backlight_color = DEFAULT_BACKLIGHT_COLOR;
    float backlight = 1.0f;
    Guid backlight_texture;
    TextureChannel backlight_channel = TextureChannel::R;

    Guid normal_texture;
    Guid roughness_texture;
    Guid metallic_texture;
    Guid ao_texture;
    float normal_scale = 1.0f;
    float roughness = 0.5f;
    float metallic = 0.0f;
    float ao_scale = 1.0f;
    TextureChannel roughness_channel = TextureChannel::G;
    TextureChannel metallic_channel = TextureChannel::B;
    TextureChannel ao_channel = TextureChannel::R;
    bool cast_shadows = true;

    ShadingModel active_model() const { return alpha_mode == AlphaMode::BLEND ? ShadingModel::DEFAULT_LIT : shading_model; }
    bool has_metallic() const { return active_model() == ShadingModel::DEFAULT_LIT; }
    bool has_roughness() const { return active_model() != ShadingModel::EYE; }
    bool has_surface() const { return active_model() != ShadingModel::UNLIT; }

    bool operator==(const MaterialParams&) const = default;
};

static_assert(std::is_trivially_copyable_v<MaterialParams>, "must be blittable");

struct MaterialAsset : MaterialParams
{
    struct ImportRecord {
        std::string source;
        std::string name;

        bool operator==(const ImportRecord&) const = default;
    };

    Guid guid;
    ImportRecord import;

    template <typename F>
    void for_each_texture(F&& p_fn) const
    {
        for (const Guid g : { mask_texture, base_color_texture, flow_texture, anisotropy_texture, normal_texture, roughness_texture, metallic_texture, ao_texture, backlight_texture, face_mask_texture, wrinkle_texture, pore_texture, skin_texture }) {
            if (g.valid()) p_fn(g);
        }
    }

    Error load(const std::filesystem::path& p_path);
    Error save(const std::filesystem::path& p_path) const;
    Error load_cooked(const std::filesystem::path& p_path);
    Error save_cooked(const std::filesystem::path& p_path) const;

    bool operator==(const MaterialAsset&) const = default;
};

}
