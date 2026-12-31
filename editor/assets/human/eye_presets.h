#pragma once
#include <core/assets/human_asset.h>
#include <cstdint>
#include <iterator>

namespace hh {

struct EyePreset
{
    static constexpr uint32_t COLUMNS = 3;

    const char* name;
    HumanEyes eyes;
};

static constexpr EyePreset EYE_PRESETS[] = {
    { "Dark Brown", { .pattern = 1, .inner_color = { 0.36f, 0.24f, 0.16f }, .outer_color = { 0.28f, 0.18f, 0.12f }, .blend = 0.45f, .ring = 0.50f } },
    { "Brown", { .pattern = 0, .inner_color = { 0.50f, 0.36f, 0.22f }, .outer_color = { 0.39f, 0.27f, 0.17f }, .blend = 0.45f, .ring = 0.45f } },
    { "Amber", { .pattern = 3, .inner_color = { 0.68f, 0.49f, 0.26f }, .outer_color = { 0.56f, 0.38f, 0.18f }, .blend = 0.50f, .ring = 0.45f } },
    { "Steel Blue", { .pattern = 1, .inner_color = { 0.50f, 0.53f, 0.56f }, .outer_color = { 0.40f, 0.44f, 0.49f }, .blend = 0.40f, .ring = 0.55f } },
    { "Ice Blue", { .pattern = 2, .inner_color = { 0.70f, 0.72f, 0.72f }, .outer_color = { 0.56f, 0.62f, 0.66f }, .blend = 0.40f, .ring = 0.60f } },
    { "Blue", { .pattern = 0, .inner_color = { 0.58f, 0.63f, 0.68f }, .outer_color = { 0.42f, 0.50f, 0.60f }, .blend = 0.40f, .ring = 0.50f } },
    { "Green", { .pattern = 1, .inner_color = { 0.47f, 0.48f, 0.36f }, .outer_color = { 0.37f, 0.41f, 0.32f }, .blend = 0.45f, .ring = 0.45f } },
    { "Olive", { .pattern = 0, .inner_color = { 0.56f, 0.49f, 0.33f }, .outer_color = { 0.44f, 0.45f, 0.35f }, .blend = 0.45f, .ring = 0.45f } },
    { "Pale Green", { .pattern = 2, .inner_color = { 0.64f, 0.62f, 0.48f }, .outer_color = { 0.52f, 0.57f, 0.49f }, .blend = 0.40f, .ring = 0.60f } },
    { "Blue Hazel", { .pattern = 3, .inner_color = { 0.60f, 0.43f, 0.28f }, .outer_color = { 0.46f, 0.54f, 0.60f }, .blend = 0.40f, .ring = 0.50f } },
    { "Green Hazel", { .pattern = 3, .inner_color = { 0.58f, 0.40f, 0.24f }, .outer_color = { 0.46f, 0.50f, 0.35f }, .blend = 0.45f, .ring = 0.50f } },
    { "Gray", { .pattern = 2, .inner_color = { 0.60f, 0.59f, 0.57f }, .outer_color = { 0.50f, 0.51f, 0.51f }, .blend = 0.40f, .ring = 0.50f } },
};
static constexpr uint32_t EYE_PRESET_COUNT = (uint32_t)std::size(EYE_PRESETS);
static constexpr uint32_t EYE_PRESET_ROWS = (EYE_PRESET_COUNT + EyePreset::COLUMNS - 1) / EyePreset::COLUMNS;

}
