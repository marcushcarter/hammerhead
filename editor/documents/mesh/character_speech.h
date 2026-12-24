#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hh {

enum class SentenceMood : uint8_t { STATEMENT, EXCLAIM, ASK, ASK_OPEN, TRAIL };

struct SpeechWord {
    std::string sounds;
    std::string text;
    SentenceMood mood = SentenceMood::STATEMENT;
    float stress = 0.0f;
    uint32_t words_left = 0;
    bool pause = false;
    bool shouted = false;
};

std::vector<SpeechWord> speech_words(std::string_view p_text);

}
