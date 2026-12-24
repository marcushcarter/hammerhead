#pragma once
#include <core/animation/breathing.h>
#include <core/animation/speech_track.h>
#include <glm/glm.hpp>
#include <array>
#include <random>
#include <string>
#include <vector>

namespace hh {

struct FaceAnimator
{
    enum Shape : uint32_t {
        BLINK_L, BLINK_R, BLINK_FIX_L, BLINK_FIX_R, EYE_WIDE_L, EYE_WIDE_R, EYE_SQUINT_L, EYE_SQUINT_R,
        SMILE_L, SMILE_R, BROW_OUTER_L, BROW_OUTER_R, BROW_INNER_L, BROW_INNER_R,
        CHEEK_SQUINT_L, CHEEK_SQUINT_R, NOSE_SNEER_L, NOSE_SNEER_R, BROW_DOWN_L, BROW_DOWN_R, JAW_OPEN,
        SHAPE_COUNT
    };

    enum Expression : uint32_t { NEUTRAL, SMILING, LAUGH, SAD, CRY, SURPRISE, ANGER, RAGE, EYE_ROLL, DISGUST, THINK, FLIRTY, PLEASURE, HEAVY_BREATHING, EXPRESSION_COUNT };
    static const std::array<const char*, EXPRESSION_COUNT> EXPRESSION_NAMES;

    struct Motion {
        float laugh = 0.0f;
        float shake = 0.0f;
        float pitch = 0.0f;
        float tilt = 0.0f;
    };

    static constexpr float EXPRESSION_RATE = 5.5f;
    static constexpr float SMILE = 0.28f;
    static constexpr float MAX_WEIGHT = 1.3f;
    static constexpr int32_t NO_SHAPE = -1;
    static constexpr int32_t BREATHING_AUTO = -1;
    static constexpr float BLUSH_RATE = 1.4f;

    std::array<int32_t, SHAPE_COUNT> shapes{};
    bool has_shapes = false;
    bool has_expressions = false;
    bool has_mouth = false;

    Expression expression = NEUTRAL;
    bool talking = false;
    SpeechTrack speech;
    float speech_time = 0.0f;
    std::mt19937 random{ 12 };
    Breathing breathing;
    int32_t chosen_breathing = BREATHING_AUTO;

    Motion motion;
    std::array<glm::vec2, 2> eyes{};
    std::vector<float> weights;
    float blush = 0.0f;
    glm::vec3 wrinkles = glm::vec3(0.0f);

    float _next_blink = 1.6f;
    float _blink = -1.0f;
    float _next_saccade = 0.5f;
    bool _double_blink = false;
    float _next_twitch = 0.5f;
    float _twitch_target = 0.0f;
    float _twitch = 0.0f;
    int _twitch_pulses = 0;
    float _next_roll = 0.4f;
    float _roll = -1.0f;
    float _next_laugh = 0.0f;
    float _laugh_time = -1.0f;
    float _laugh_length = 1.0f;
    float _laugh_power = 0.0f;
    float _laugh_phase = 0.0f;
    float _laugh_drive = 0.0f;
    float _laugh_ripple = 0.0f;
    float _laugh_body = 0.0f;
    float _laugh_lean = 0.0f;
    std::array<std::vector<float>, VISEME_COUNT> _viseme_weights;
    std::vector<std::vector<float>> _quiver_weights;
    std::vector<float> _mouth;
    std::vector<float> _mouth_target;
    std::vector<float> _mouth_keep;
    size_t _talk_next = 0;
    float _talk_level = 0.0f;
    float _talk_closure = 0.0f;
    float _talk_brow = 0.0f;
    float _talk_brow_target = 0.0f;
    float _talk_tilt = 0.0f;
    float _talk_tilt_target = 0.0f;
    float _talk_away = 0.0f;
    float _talk_away_target = 0.0f;
    float _talk_settle = 0.0f;
    float _talk_settle_target = 0.0f;
    float _talk_stress = 0.0f;
    float _talk_stress_target = 0.0f;
    std::array<std::vector<float>, EXPRESSION_COUNT> _expression_weights;
    std::array<float, EXPRESSION_COUNT> _expression_levels{};
    glm::vec2 _saccade = glm::vec2(0.0f);
    glm::vec2 _eye = glm::vec2(0.0f);
    glm::vec2 _spasm = glm::vec2(0.0f);
    double _time = 0.0;

    void bind(const std::vector<std::string>& p_shapes);
    void say(SpeechTrack p_speech);
    void stop();
    void advance(float p_dt);
    void pose(float p_dt, const glm::vec2& p_look);

    float _range(float p_min, float p_max);
    float _noise(float p_rate, float p_seed) const;
    float _blink_amount(float p_dt);
    float _twitch_amount(float p_dt);
    float _roll_progress(float p_dt);
    void _update_laugh(float p_dt);
    void _update_talk(float p_dt);
    void _update_gaze(float p_dt, const glm::vec2& p_look);
    void _blend_sounds();
    void _blend_expressions(float p_dt);
    void _apply_quiver();
    void _apply_mouth();
    void _apply_breathing();
    void _update_skin(float p_dt);
    float _shape_level(Shape p_left) const;
    void _scale(Shape p_left, uint32_t p_side, float p_factor);
    void _add(Shape p_left, uint32_t p_side, float p_weight);
};

}
