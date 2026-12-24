#pragma once
#include <cstdint>
#include <random>
#include <string_view>
#include <vector>

namespace hh {

enum Viseme : uint32_t {
    VISEME_REST, VISEME_P, VISEME_F, VISEME_TH, VISEME_D, VISEME_K, VISEME_CH, VISEME_S, VISEME_R,
    VISEME_A, VISEME_E, VISEME_I, VISEME_O, VISEME_U,
    VISEME_COUNT
};

struct SpokenSound {
    Viseme viseme = VISEME_REST;
    float start = 0.0f;
    float duration = 0.0f;
    float volume = 1.0f;
    float stress = 0.0f;
    float brow = 0.0f;
    float tilt = 0.0f;
    float away = 0.0f;
    bool settle = false;
};

struct SpeechTrack
{
    std::vector<SpokenSound> sounds;
    float speech_end = 0.0f;
    float end = 0.0f;

    bool empty() const { return sounds.empty(); }
    static SpeechTrack from_text(std::string_view p_text, std::mt19937& r_random);
};

}
