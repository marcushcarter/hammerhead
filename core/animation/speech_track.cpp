#include <core/animation/speech_track.h>
#include <core/animation/character_speech.h>

namespace hh {

static constexpr float LEAD_IN = 0.14f;

static Viseme _viseme_of(char p_sound)
{
    switch (p_sound) {
        case 'P': return VISEME_P;
        case 'F': return VISEME_F;
        case 'T': return VISEME_TH;
        case 'D': return VISEME_D;
        case 'K': return VISEME_K;
        case 'C': return VISEME_CH;
        case 'S': return VISEME_S;
        case 'R': return VISEME_R;
        case 'A': return VISEME_A;
        case 'E': return VISEME_E;
        case 'I': return VISEME_I;
        case 'O': return VISEME_O;
        case 'U': return VISEME_U;
        default: return VISEME_REST;
    }
}

SpeechTrack SpeechTrack::from_text(std::string_view p_text, std::mt19937& r_random)
{
    const auto range = [&](float p_min, float p_max) { return std::uniform_real_distribution<float>(p_min, p_max)(r_random); };
    const std::vector<SpeechWord> words = speech_words(p_text);
    SpeechTrack track;
    const float tempo = range(0.92f, 1.12f);
    const float side = range(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;
    float at = LEAD_IN;
    track.sounds.push_back({ .duration = LEAD_IN });
    track.speech_end = at;
    for (size_t i = 0; i < words.size(); ++i) {
        const SpeechWord& w = words[i];
        const bool sentence_end = w.words_left == 0;
        const float closing = w.words_left < 3 ? 1.0f - (float)w.words_left / 3.0f : 0.0f;
        const bool exclaim = w.mood == SentenceMood::EXCLAIM;
        const bool trail = w.mood == SentenceMood::TRAIL;
        const float stress = w.stress * (exclaim ? 1.35f : 1.0f);

        SpokenSound sound;
        if (w.mood == SentenceMood::ASK) {
            sound.brow = closing;
            sound.tilt = 0.06f * side * closing;
        } else if (w.mood == SentenceMood::ASK_OPEN) {
            sound.brow = -0.6f;
            sound.tilt = 0.03f * side * closing;
        }
        if (trail) sound.away = side * closing;

        const float loud = (0.85f + 0.22f * w.stress) * range(0.94f, 1.06f) * (exclaim ? 1.2f : 1.0f) * (trail ? 1.0f - 0.45f * closing : 1.0f);
        const float slow = tempo * (1.0f + 0.1f * w.stress) * (exclaim ? 0.92f : 1.0f) * (sentence_end ? 1.35f : 1.0f) * (trail ? 1.0f + 0.25f * closing : 1.0f);
        float vowel_volume = 1.0f;
        for (const char c : w.sounds) {
            sound.viseme = _viseme_of(c);
            sound.start = at;
            const bool vowel = sound.viseme >= VISEME_A;
            const bool first = vowel && vowel_volume == 1.0f;
            sound.duration = (vowel ? range(0.09f, 0.16f) : range(0.06f, 0.085f)) * slow;
            sound.volume = vowel ? loud * vowel_volume * range(0.88f, 1.12f) : 1.0f;
            sound.stress = first ? stress : 0.0f;
            if (vowel) vowel_volume = 0.78f;
            at += sound.duration;
            track.sounds.push_back(sound);
        }

        const bool line_end = i + 1 == words.size();
        if (line_end) track.speech_end = at;
        if (!sentence_end && !w.pause) continue;
        sound.viseme = VISEME_REST;
        sound.start = at;
        sound.volume = 1.0f;
        sound.stress = 0.0f;
        sound.settle = sentence_end && (w.mood == SentenceMood::STATEMENT || trail);
        if (line_end) sound.duration = range(1.0f, 1.8f);
        else if (!sentence_end) sound.duration = range(0.18f, 0.32f);
        else if (trail) sound.duration = range(0.6f, 0.9f);
        else if (exclaim) sound.duration = range(0.35f, 0.5f);
        else sound.duration = range(0.42f, 0.6f);
        at += sound.duration;
        track.sounds.push_back(sound);
    }
    if (words.empty()) at += 1.0f;
    track.end = at;
    return track;
}

}
