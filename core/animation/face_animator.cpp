#include <core/animation/face_animator.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/noise.hpp>
#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace hh {

using glm::vec2;

static constexpr const char* SHAPE_NAMES[] = {
    "eyeBlinkLeft", "eyeBlinkRight", "blinkFixLeft", "blinkFixRight", "eyeWideLeft", "eyeWideRight", "eyeSquintLeft", "eyeSquintRight",
    "mouthSmileLeft", "mouthSmileRight", "browOuterUpLeft", "browOuterUpRight", "browInnerUpLeft", "browInnerUpRight",
    "cheekSquintLeft", "cheekSquintRight", "noseSneerLeft", "noseSneerRight", "browDownLeft", "browDownRight", "jawOpen",
};
static_assert(std::size(SHAPE_NAMES) == FaceAnimator::SHAPE_COUNT);

struct ExpressionShape { FaceAnimator::Expression expression; const char* shape; float weight; };

static constexpr ExpressionShape EXPRESSION_SHAPES[] = {
    { FaceAnimator::SMILING, "mouthSmileLeft", 0.55f }, { FaceAnimator::SMILING, "mouthSmileRight", 0.50f }, { FaceAnimator::SMILING, "cheekSquintLeft", 0.45f },
    { FaceAnimator::SMILING, "cheekSquintRight", 0.42f }, { FaceAnimator::SMILING, "eyeSquintLeft", 0.18f }, { FaceAnimator::SMILING, "eyeSquintRight", 0.18f },
    { FaceAnimator::SMILING, "mouthDimpleLeft", 0.20f }, { FaceAnimator::SMILING, "mouthDimpleRight", 0.16f }, { FaceAnimator::SMILING, "browOuterUpLeft", 0.08f },
    { FaceAnimator::LAUGH, "mouthSmileLeft", 0.60f }, { FaceAnimator::LAUGH, "mouthSmileRight", 0.58f }, { FaceAnimator::LAUGH, "jawOpen", 0.08f },
    { FaceAnimator::LAUGH, "cheekSquintLeft", 0.80f }, { FaceAnimator::LAUGH, "cheekSquintRight", 0.80f }, { FaceAnimator::LAUGH, "eyeSquintLeft", 0.32f },
    { FaceAnimator::LAUGH, "eyeSquintRight", 0.32f }, { FaceAnimator::LAUGH, "mouthUpperUpLeft", 0.28f }, { FaceAnimator::LAUGH, "mouthUpperUpRight", 0.28f },
    { FaceAnimator::LAUGH, "browInnerUp", 0.15f }, { FaceAnimator::LAUGH, "noseSneerLeft", 0.12f }, { FaceAnimator::LAUGH, "noseSneerRight", 0.12f },
    { FaceAnimator::SAD, "browInnerUp", 0.80f }, { FaceAnimator::SAD, "mouthFrownLeft", 0.50f }, { FaceAnimator::SAD, "mouthFrownRight", 0.52f },
    { FaceAnimator::SAD, "mouthShrugLower", 0.35f }, { FaceAnimator::SAD, "eyeSquintLeft", 0.15f }, { FaceAnimator::SAD, "eyeSquintRight", 0.15f },
    { FaceAnimator::SAD, "browDownLeft", 0.12f }, { FaceAnimator::SAD, "browDownRight", 0.12f },
    { FaceAnimator::CRY, "browInnerUp", 0.95f }, { FaceAnimator::CRY, "browDownLeft", 0.25f }, { FaceAnimator::CRY, "browDownRight", 0.22f },
    { FaceAnimator::CRY, "eyeSquintLeft", 0.55f }, { FaceAnimator::CRY, "eyeSquintRight", 0.60f }, { FaceAnimator::CRY, "cheekSquintLeft", 0.40f },
    { FaceAnimator::CRY, "cheekSquintRight", 0.40f }, { FaceAnimator::CRY, "mouthFrownLeft", 0.70f }, { FaceAnimator::CRY, "mouthFrownRight", 0.74f },
    { FaceAnimator::CRY, "mouthStretch", 0.25f }, { FaceAnimator::CRY, "mouthLowerDown", 0.12f }, { FaceAnimator::CRY, "mouthShrugLower", 0.40f },
    { FaceAnimator::CRY, "noseSneerLeft", 0.15f }, { FaceAnimator::CRY, "noseSneerRight", 0.15f }, { FaceAnimator::CRY, "jawOpen", 0.06f },
    { FaceAnimator::SURPRISE, "browInnerUp", 0.75f }, { FaceAnimator::SURPRISE, "browOuterUpLeft", 0.75f }, { FaceAnimator::SURPRISE, "browOuterUpRight", 0.75f },
    { FaceAnimator::SURPRISE, "eyeWideLeft", 0.60f }, { FaceAnimator::SURPRISE, "eyeWideRight", 0.60f }, { FaceAnimator::SURPRISE, "jawOpen", 0.27f },
    { FaceAnimator::SURPRISE, "mouthFunnel", 0.20f },
    { FaceAnimator::ANGER, "browDownLeft", 0.90f }, { FaceAnimator::ANGER, "browDownRight", 0.92f }, { FaceAnimator::ANGER, "eyeSquintLeft", 0.40f },
    { FaceAnimator::ANGER, "eyeSquintRight", 0.40f }, { FaceAnimator::ANGER, "noseSneerLeft", 0.40f }, { FaceAnimator::ANGER, "noseSneerRight", 0.42f },
    { FaceAnimator::ANGER, "mouthPressLeft", 0.50f }, { FaceAnimator::ANGER, "mouthPressRight", 0.50f }, { FaceAnimator::ANGER, "mouthFrownLeft", 0.25f },
    { FaceAnimator::ANGER, "mouthFrownRight", 0.25f }, { FaceAnimator::ANGER, "jawForward", 0.15f },
    { FaceAnimator::RAGE, "browDownLeft", 1.00f }, { FaceAnimator::RAGE, "browDownRight", 0.90f }, { FaceAnimator::RAGE, "eyeSquintLeft", 0.45f },
    { FaceAnimator::RAGE, "eyeWideRight", 0.35f }, { FaceAnimator::RAGE, "noseSneerLeft", 0.60f }, { FaceAnimator::RAGE, "noseSneerRight", 0.40f },
    { FaceAnimator::RAGE, "mouthPressLeft", 0.60f }, { FaceAnimator::RAGE, "mouthPressRight", 0.60f }, { FaceAnimator::RAGE, "mouthFrownLeft", 0.25f },
    { FaceAnimator::RAGE, "mouthFrownRight", 0.25f }, { FaceAnimator::RAGE, "jawForward", 0.25f },
    { FaceAnimator::EYE_ROLL, "browDownLeft", 0.90f }, { FaceAnimator::EYE_ROLL, "browDownRight", 0.75f }, { FaceAnimator::EYE_ROLL, "noseSneerLeft", 0.80f },
    { FaceAnimator::EYE_ROLL, "noseSneerRight", 0.55f }, { FaceAnimator::EYE_ROLL, "mouthUpperUpLeft", 0.40f }, { FaceAnimator::EYE_ROLL, "mouthUpperUpRight", 0.20f },
    { FaceAnimator::EYE_ROLL, "mouthFrownLeft", 0.35f }, { FaceAnimator::EYE_ROLL, "mouthFrownRight", 0.35f }, { FaceAnimator::EYE_ROLL, "eyeSquintLeft", 0.35f },
    { FaceAnimator::EYE_ROLL, "eyeSquintRight", 0.25f },
    { FaceAnimator::DISGUST, "noseSneerLeft", 0.85f }, { FaceAnimator::DISGUST, "noseSneerRight", 0.70f }, { FaceAnimator::DISGUST, "mouthUpperUpLeft", 0.42f },
    { FaceAnimator::DISGUST, "mouthUpperUpRight", 0.28f }, { FaceAnimator::DISGUST, "browDownLeft", 0.45f }, { FaceAnimator::DISGUST, "browDownRight", 0.40f },
    { FaceAnimator::DISGUST, "mouthFrownLeft", 0.30f }, { FaceAnimator::DISGUST, "mouthFrownRight", 0.30f }, { FaceAnimator::DISGUST, "eyeSquintLeft", 0.40f },
    { FaceAnimator::DISGUST, "eyeSquintRight", 0.35f },
    { FaceAnimator::THINK, "browDownLeft", 0.35f }, { FaceAnimator::THINK, "browOuterUpRight", 0.50f }, { FaceAnimator::THINK, "mouthLeft", 0.28f },
    { FaceAnimator::THINK, "mouthPressLeft", 0.35f }, { FaceAnimator::THINK, "mouthPressRight", 0.25f }, { FaceAnimator::THINK, "eyeSquintLeft", 0.25f },
    { FaceAnimator::THINK, "mouthPucker", 0.12f },
    { FaceAnimator::FLIRTY, "mouthSmileLeft", 0.62f }, { FaceAnimator::FLIRTY, "mouthSmileRight", 0.28f }, { FaceAnimator::FLIRTY, "eyeSquintLeft", 0.30f },
    { FaceAnimator::FLIRTY, "eyeSquintRight", 0.38f }, { FaceAnimator::FLIRTY, "browOuterUpLeft", 0.50f }, { FaceAnimator::FLIRTY, "browDownRight", 0.12f },
    { FaceAnimator::FLIRTY, "mouthPucker", 0.10f },   
    { FaceAnimator::PLEASURE, "browInnerUp", 0.12f }, { FaceAnimator::PLEASURE, "jawOpen", 0.08f },
    { FaceAnimator::PLEASURE, "jawOpen", 0.14f }, { FaceAnimator::PLEASURE, "mouthFunnel", 0.14f }, { FaceAnimator::PLEASURE, "mouthPucker", 0.12f },
    { FaceAnimator::PLEASURE, "mouthUpperUpLeft", 0.20f }, { FaceAnimator::PLEASURE, "mouthUpperUpRight", 0.20f },
    { FaceAnimator::PLEASURE, "mouthLowerDownLeft", 0.10f }, { FaceAnimator::PLEASURE, "mouthLowerDownRight", 0.10f },
    { FaceAnimator::HEAVY_BREATHING, "browInnerUp", 0.40f }, { FaceAnimator::HEAVY_BREATHING, "browDownLeft", 0.12f }, { FaceAnimator::HEAVY_BREATHING, "browDownRight", 0.12f },
    { FaceAnimator::HEAVY_BREATHING, "eyeSquintLeft", 0.18f }, { FaceAnimator::HEAVY_BREATHING, "eyeSquintRight", 0.18f }, { FaceAnimator::HEAVY_BREATHING, "jawOpen", 0.08f },
    { FaceAnimator::HEAVY_BREATHING, "mouthPart", 0.35f }, { FaceAnimator::HEAVY_BREATHING, "mouthStretch", 0.10f },
};

struct ExpressionBlush { FaceAnimator::Expression expression; float amount; };

static constexpr ExpressionBlush EXPRESSION_BLUSH[] = {
    { FaceAnimator::FLIRTY, 0.60f },
    { FaceAnimator::PLEASURE, 0.90f },
};

struct ExpressionBreathing { FaceAnimator::Expression expression; Breathing::Level level; };

static constexpr ExpressionBreathing EXPRESSION_BREATHING[] = {
    { FaceAnimator::SAD, Breathing::CALM },
    { FaceAnimator::THINK, Breathing::CALM },
    { FaceAnimator::CRY, Breathing::DEEP },
    { FaceAnimator::ANGER, Breathing::DEEP },
    { FaceAnimator::RAGE, Breathing::DEEP },
    { FaceAnimator::PLEASURE, Breathing::HEAVY },
    { FaceAnimator::HEAVY_BREATHING, Breathing::HEAVY },
};

struct ExpressionEyes { FaceAnimator::Expression expression; vec2 roll; vec2 lid; float yaw = 0.0f; };

static constexpr ExpressionEyes EXPRESSION_EYES[] = {
    { FaceAnimator::DISGUST, vec2(0.0f), vec2(0.08f), 0.40f },
    { FaceAnimator::PLEASURE, vec2(0.48f, 0.30f), vec2(0.44f, 0.28f) },
};

struct ExpressionTwitch { FaceAnimator::Expression expression; vec2 eyes; vec2 strength; vec2 gap; float tremor = 0.0f; float jerk = 0.03f; };

static constexpr ExpressionTwitch EXPRESSION_TWITCHES[] = {
    { FaceAnimator::RAGE, vec2(1.0f, 0.0f), vec2(0.25f, 0.65f), vec2(0.5f, 2.0f), 0.006f },
    { FaceAnimator::PLEASURE, vec2(1.0f, 0.0f), vec2(0.20f, 0.45f), vec2(0.4f, 1.5f), 0.0f, 0.0f },
};

struct ExpressionRoll { FaceAnimator::Expression expression; float yaw; float up; float duration; vec2 gap; };

static constexpr ExpressionRoll EXPRESSION_ROLLS[] = {
    { FaceAnimator::EYE_ROLL, 0.40f, 0.32f, 1.1f, vec2(1.2f, 2.8f) },
};

struct ExpressionQuiver { FaceAnimator::Expression expression; const char* shape; float weight; float rate; };

static constexpr ExpressionQuiver EXPRESSION_QUIVERS[] = {
    { FaceAnimator::CRY, "mouthLowerDown", 0.18f, 5.0f },
    { FaceAnimator::CRY, "mouthPucker", 0.08f, 4.5f },
    { FaceAnimator::CRY, "mouthFrownLeft", 0.18f, 4.0f },
    { FaceAnimator::CRY, "mouthFrownRight", 0.18f, 4.0f },
    { FaceAnimator::CRY, "browInnerUp", 0.12f, 2.5f },

    
    { FaceAnimator::PLEASURE, "mouthUpperUp", 0.24f, 6.5f },
    { FaceAnimator::PLEASURE, "mouthLowerDown", 0.10f, 5.5f },
};

struct VisemeShape { Viseme viseme; const char* shape; float weight; };

static constexpr VisemeShape VISEME_SHAPES[] = {
    { VISEME_P, "mouthPress", 0.50f },
    { VISEME_F, "mouthPress", 0.15f }, { VISEME_F, "mouthUpperUp", 0.25f }, { VISEME_F, "jawOpen", 0.04f },
    { VISEME_TH, "jawOpen", 0.10f }, { VISEME_TH, "mouthPart", 0.50f }, { VISEME_TH, "mouthLowerDown", 0.10f },
    { VISEME_D, "jawOpen", 0.09f }, { VISEME_D, "mouthPart", 0.40f }, { VISEME_D, "mouthStretch", 0.10f },
    { VISEME_K, "jawOpen", 0.13f }, { VISEME_K, "mouthPart", 0.40f },
    { VISEME_CH, "mouthFunnel", 0.55f }, { VISEME_CH, "mouthPucker", 0.15f }, { VISEME_CH, "jawOpen", 0.05f },
    { VISEME_S, "mouthStretch", 0.30f }, { VISEME_S, "mouthLowerDown", 0.20f }, { VISEME_S, "mouthUpperUp", 0.12f }, { VISEME_S, "jawOpen", 0.03f },
    { VISEME_R, "mouthPucker", 0.30f }, { VISEME_R, "mouthFunnel", 0.20f }, { VISEME_R, "jawOpen", 0.08f },
    { VISEME_A, "jawOpen", 0.32f }, { VISEME_A, "mouthLowerDown", 0.15f }, { VISEME_A, "mouthPart", 0.30f },
    { VISEME_E, "jawOpen", 0.20f }, { VISEME_E, "mouthStretch", 0.30f }, { VISEME_E, "mouthUpperUp", 0.10f },
    { VISEME_I, "jawOpen", 0.07f }, { VISEME_I, "mouthStretch", 0.45f }, { VISEME_I, "mouthLowerDown", 0.20f }, { VISEME_I, "mouthSmile", 0.12f },
    { VISEME_O, "jawOpen", 0.20f }, { VISEME_O, "mouthFunnel", 0.60f }, { VISEME_O, "mouthPucker", 0.25f },
    { VISEME_U, "jawOpen", 0.07f }, { VISEME_U, "mouthPucker", 0.60f }, { VISEME_U, "mouthFunnel", 0.20f },
};

struct VisemeBlend { float pull; float hold; float spread; };

static constexpr VisemeBlend VISEME_BLENDS[] = {
    { 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.30f, 0.45f },
    { 0.0f, 0.20f, 0.45f },
    { 0.6f, 0.10f, 0.70f },
    { 0.4f, 0.10f, 0.70f },
    { 0.35f, 0.10f, 0.70f },
    { 1.1f, 0.10f, 0.90f },
    { 0.9f, 0.10f, 0.70f },
    { 0.7f, 0.10f, 0.90f },
    { 1.0f, 0.10f, 0.60f },
    { 1.0f, 0.10f, 0.60f },
    { 1.0f, 0.10f, 0.60f },
    { 1.3f, 0.10f, 0.75f },
    { 1.3f, 0.10f, 0.80f },
};
static_assert(std::size(VISEME_BLENDS) == VISEME_COUNT);

static bool _shape_weight(const std::vector<std::string>& p_shapes, std::string_view p_name, float p_weight, std::vector<float>& r_target)
{
    const auto apply = [&](std::string_view p_shape) {
        const auto it = std::find(p_shapes.begin(), p_shapes.end(), p_shape);
        if (it == p_shapes.end()) return false;
        float& w = r_target[it - p_shapes.begin()];
        w = std::max(w, p_weight);
        return true;
    };
    if (apply(p_name)) return true;
    for (const std::string_view side : { std::string_view("Left"), std::string_view("Right") }) {
        if (p_name.ends_with(side)) return apply(p_name.substr(0, p_name.size() - side.size()));
    }
    const bool left = apply(std::string(p_name) + "Left");
    const bool right = apply(std::string(p_name) + "Right");
    return left || right;
}

const std::array<const char*, FaceAnimator::EXPRESSION_COUNT> FaceAnimator::EXPRESSION_NAMES = {
    "Neutral", "Smile", "Laugh", "Sad", "Cry", "Surprise", "Anger", "Rage", "Eye Roll", "Disgust", "Think", "Flirty", "Pleasure", "Heavy Breathing",
};

static constexpr float TALK_KEEP_MOOD = 0.7f;
static constexpr float TALK_KEEP_MOUTH = 0.3f;

float FaceAnimator::_range(float p_min, float p_max)
{
    return std::uniform_real_distribution<float>(p_min, p_max)(random);
}

float FaceAnimator::_noise(float p_rate, float p_seed) const
{
    return glm::simplex(vec2((float)_time * p_rate, p_seed));
}

void FaceAnimator::bind(const std::vector<std::string>& p_shapes)
{
    weights.assign(p_shapes.size(), 0.0f);
    for (uint32_t i = 0; i < SHAPE_COUNT; ++i) {
        const auto it = std::find(p_shapes.begin(), p_shapes.end(), SHAPE_NAMES[i]);
        shapes[i] = it == p_shapes.end() ? NO_SHAPE : (int32_t)(it - p_shapes.begin());
    }
    has_shapes = shapes[BLINK_L] != NO_SHAPE && shapes[BLINK_R] != NO_SHAPE;

    has_expressions = false;
    _expression_levels.fill(0.0f);
    breathing = {};
    blush = 0.0f;
    wrinkles = glm::vec3(0.0f);
    _expression_levels[NEUTRAL] = 1.0f;
    expression = NEUTRAL;
    for (std::vector<float>& w : _expression_weights) w.assign(p_shapes.size(), 0.0f);

    for (const ExpressionShape& s : EXPRESSION_SHAPES) {
        if (_shape_weight(p_shapes, s.shape, s.weight, _expression_weights[s.expression])) has_expressions = true;
    }

    _quiver_weights.assign(std::size(EXPRESSION_QUIVERS), std::vector<float>(p_shapes.size(), 0.0f));
    for (size_t i = 0; i < _quiver_weights.size(); ++i) _shape_weight(p_shapes, EXPRESSION_QUIVERS[i].shape, EXPRESSION_QUIVERS[i].weight, _quiver_weights[i]);

    has_mouth = false;
    stop();
    _talk_level = 0.0f;
    _mouth.assign(p_shapes.size(), 0.0f);
    _mouth_target.assign(p_shapes.size(), 0.0f);
    for (std::vector<float>& w : _viseme_weights) w.assign(p_shapes.size(), 0.0f);
    for (const VisemeShape& s : VISEME_SHAPES) {
        if (_shape_weight(p_shapes, s.shape, s.weight, _viseme_weights[s.viseme])) has_mouth = true;
    }

    _mouth_keep.assign(p_shapes.size(), 1.0f);
    for (size_t i = 0; i < p_shapes.size(); ++i) {
        const std::string_view name = p_shapes[i];
        if (name.starts_with("mouthSmile") || name.starts_with("mouthFrown")) _mouth_keep[i] = TALK_KEEP_MOOD;
        else if (name.starts_with("mouth") || name.starts_with("jaw")) _mouth_keep[i] = TALK_KEEP_MOUTH;
    }
}

void FaceAnimator::say(SpeechTrack p_speech)
{
    speech = std::move(p_speech);
    speech_time = 0.0f;
    _talk_next = 0;
}

void FaceAnimator::stop()
{
    speech = {};
    speech_time = 0.0f;
    _talk_next = 0;
    _talk_brow_target = 0.0f;
    _talk_tilt_target = 0.0f;
    _talk_away_target = 0.0f;
    _talk_settle_target = 0.0f;
}

void FaceAnimator::advance(float p_dt)
{
    _time += p_dt;
    _update_talk(p_dt);
    _update_laugh(p_dt);
    breathing.level = Breathing::NORMAL;
    for (const ExpressionBreathing& e : EXPRESSION_BREATHING) if (e.expression == expression) breathing.level = e.level;
    if (chosen_breathing != BREATHING_AUTO) breathing.level = (Breathing::Level)chosen_breathing;
    breathing.advance(p_dt, random);
    const float twitch = _twitch_amount(p_dt);
    _spasm = vec2(0.0f);
    float tremor = 0.0f;
    float jerk = 0.0f;
    for (const ExpressionTwitch& e : EXPRESSION_TWITCHES) {
        const float level = _expression_levels[e.expression];
        _spasm += e.eyes * (twitch * level);
        tremor += e.tremor * level;
        jerk += e.jerk * (e.eyes.x - e.eyes.y) * twitch * level;
    }
    const float laugh = _expression_levels[LAUGH];
    motion.laugh = _laugh_drive * laugh;
    motion.shake = _laugh_body * laugh;
    motion.pitch = -0.09f * motion.laugh + 0.012f * motion.shake + (0.045f * _talk_stress + 0.03f * _talk_settle) * _talk_level - 0.012f * breathing.chest * breathing.effort;
    motion.tilt = tremor * _noise(9.0f, 50.0f) + jerk + 0.07f * _laugh_lean * motion.laugh + _talk_tilt * _talk_level;
}

void FaceAnimator::_scale(Shape p_left, uint32_t p_side, float p_factor)
{
    const int32_t shape = shapes[p_left + p_side];
    if (shape != NO_SHAPE) weights[shape] *= p_factor;
}

void FaceAnimator::_add(Shape p_left, uint32_t p_side, float p_weight)
{
    const int32_t shape = shapes[p_left + p_side];
    if (shape != NO_SHAPE) weights[shape] = glm::clamp(weights[shape] + p_weight, 0.0f, MAX_WEIGHT);
}

float FaceAnimator::_blink_amount(float p_dt)
{
    static constexpr float CLOSE = 0.075f;
    static constexpr float HOLD = 0.03f;
    static constexpr float OPEN = 0.17f;
    _next_blink -= p_dt;
    if (_next_blink < 0.0f && _blink < 0.0f) {
        _blink = 0.0f;
        _next_blink = _range(2.2f, 6.0f);
        _double_blink = _range(0.0f, 1.0f) < 0.15f;
    }
    if (_blink < 0.0f) return 0.0f;

    _blink += p_dt;
    if (_blink > CLOSE + HOLD + OPEN) {
        _blink = -1.0f;
        if (_double_blink) _next_blink = 0.08f;
        _double_blink = false;
        return 0.0f;
    }
    if (_blink < CLOSE) return glm::smoothstep(0.0f, CLOSE, _blink);
    return 1.0f - glm::smoothstep(0.0f, OPEN, _blink - CLOSE - HOLD);
}

float FaceAnimator::_twitch_amount(float p_dt)
{
    static constexpr float ATTACK = 70.0f;
    static constexpr float DECAY = 20.0f;
    const auto it = std::find_if(std::begin(EXPRESSION_TWITCHES), std::end(EXPRESSION_TWITCHES), [&](const ExpressionTwitch& e) { return e.expression == expression; });
    if (it == std::end(EXPRESSION_TWITCHES)) {
        _twitch_pulses = 0;
        _next_twitch = 0.5f;
    } else if ((_next_twitch -= p_dt) <= 0.0f) {
        if (_twitch_pulses <= 0) _twitch_pulses = std::uniform_int_distribution<int>(2, 6)(random);
        _twitch_target = _range(it->strength.x, it->strength.y);
        _next_twitch = --_twitch_pulses > 0 ? _range(0.05f, 0.13f) : _range(it->gap.x, it->gap.y);
    }
    _twitch = glm::mix(_twitch, _twitch_target, 1.0f - std::exp(-p_dt * ATTACK));
    _twitch_target *= std::exp(-p_dt * DECAY);
    return _twitch;
}

float FaceAnimator::_roll_progress(float p_dt)
{
    const auto it = std::find_if(std::begin(EXPRESSION_ROLLS), std::end(EXPRESSION_ROLLS), [&](const ExpressionRoll& e) { return e.expression == expression; });
    if (it == std::end(EXPRESSION_ROLLS)) {
        _next_roll = 0.4f;
        if (_roll < 0.0f) return 0.0f;
    } else if (_roll < 0.0f) {
        if ((_next_roll -= p_dt) > 0.0f) return 0.0f;
        _roll = 0.0f;
        _next_roll = _range(it->gap.x, it->gap.y);
    }
    _roll += p_dt / (it == std::end(EXPRESSION_ROLLS) ? 1.0f : it->duration);
    if (_roll >= 1.0f) {
        _roll = -1.0f;
        return 0.0f;
    }
    return glm::smoothstep(0.0f, 1.0f, _roll);
}

void FaceAnimator::_update_laugh(float p_dt)
{
    static constexpr float RISE = 0.4f;
    static constexpr float RATE_START = 4.4f;
    static constexpr float RATE_END = 3.0f;
    static constexpr float BODY_RATE = 12.0f;
    if (expression != LAUGH) _next_laugh = 0.15f;
    else if (_laugh_time < 0.0f && (_next_laugh -= p_dt) <= 0.0f) {
        _laugh_time = 0.0f;
        _laugh_phase = 0.0f;
        _laugh_length = _range(1.4f, 2.6f);
        _laugh_power = _range(0.55f, 1.0f);
        _laugh_lean = _range(-1.0f, 1.0f);
        _next_laugh = _range(1.4f, 3.5f);
    }

    _laugh_drive = 0.0f;
    _laugh_ripple = 0.0f;
    if (_laugh_time >= 0.0f) {
        _laugh_time += p_dt;
        const float along = std::min(_laugh_time / _laugh_length, 1.0f);
        _laugh_phase += p_dt * glm::two_pi<float>() * glm::mix(RATE_START, RATE_END, along);
        _laugh_drive = _laugh_power * glm::smoothstep(0.0f, RISE, _laugh_time) * (1.0f - glm::smoothstep(0.4f, 1.0f, along));
        _laugh_ripple = _laugh_drive * (0.5f - 0.5f * std::cos(_laugh_phase));
        if (along >= 1.0f) _laugh_time = -1.0f;
    }
    _laugh_body = glm::mix(_laugh_body, _laugh_ripple, 1.0f - std::exp(-p_dt * BODY_RATE));
}

void FaceAnimator::_blend_sounds()
{
    std::fill(_mouth_target.begin(), _mouth_target.end(), 0.0f);
    float total = 0.0f;
    float closure = 0.0f;
    float hiss = 0.0f;
    const SpokenSound* closing = nullptr;
    for (const SpokenSound& s : speech.sounds) {
        const VisemeBlend& b = VISEME_BLENDS[s.viseme];
        const float hold = s.viseme == VISEME_REST ? std::max(s.duration * 0.5f - 0.05f, 0.0f) : s.duration * b.hold;
        const float spread = s.viseme == VISEME_REST ? 0.06f : s.duration * b.spread;
        const float away = std::max(std::abs(speech_time - s.start - s.duration * 0.5f) - hold, 0.0f) / spread;
        if (away > 3.5f) continue;
        const float reach = std::exp(-0.5f * away * away);
        if (b.pull <= 0.0f) {
            if (reach <= closure) continue;
            closure = reach;
            closing = &s;
            continue;
        }
        const float pull = b.pull * reach;
        total += pull;
        if (s.viseme == VISEME_S) hiss += pull;
        const std::vector<float>& shape = _viseme_weights[s.viseme];
        for (size_t i = 0; i < _mouth_target.size(); ++i) _mouth_target[i] += shape[i] * s.volume * pull;
    }
    const float normalize = total > 1e-5f ? 1.0f / total : 0.0f;
    const float drift = 1.0f + 0.12f * glm::simplex(vec2((float)_time * 0.9f, 80.0f));
    for (size_t i = 0; i < _mouth_target.size(); ++i) {
        const float shut = closing ? _viseme_weights[closing->viseme][i] : 0.0f;
        _mouth_target[i] = glm::mix(_mouth_target[i] * normalize * drift, shut, closure);
    }
    _talk_closure = std::max(closure, 0.6f * hiss * normalize);
}

void FaceAnimator::_update_talk(float p_dt)
{
    const bool speak = talking && has_mouth;
    _talk_level = glm::mix(_talk_level, speak ? 1.0f : 0.0f, 1.0f - std::exp(-p_dt * 8.0f));
    if (_talk_next > 0 && speech.sounds[_talk_next - 1].start > speech_time) _talk_next = 0;
    if (speech.empty()) {
        std::fill(_mouth_target.begin(), _mouth_target.end(), 0.0f);
        _talk_closure = 0.0f;
    } else {
        for (; _talk_next < speech.sounds.size() && speech.sounds[_talk_next].start <= speech_time; ++_talk_next) {
            const SpokenSound& s = speech.sounds[_talk_next];
            _talk_stress_target = std::max(_talk_stress_target, s.stress);
            _talk_brow_target = s.brow;
            _talk_tilt_target = s.tilt;
            _talk_away_target = s.away;
            _talk_settle_target = s.settle ? 1.0f : 0.0f;
            if (s.settle && _blink < 0.0f && _range(0.0f, 1.0f) < 0.7f) _blink = 0.0f;
        }
        _blend_sounds();
    }
    const float blend = 1.0f - std::exp(-p_dt * (speech.empty() ? 14.0f : 55.0f));
    for (size_t i = 0; i < _mouth.size(); ++i) _mouth[i] = glm::mix(_mouth[i], _mouth_target[i], blend);
    _talk_stress = glm::mix(_talk_stress, _talk_stress_target, 1.0f - std::exp(-p_dt * 14.0f));
    _talk_stress_target *= std::exp(-p_dt * 5.0f);
    const float follow = 1.0f - std::exp(-p_dt * 7.0f);
    const float settle = 1.0f - std::exp(-p_dt * 4.0f);
    _talk_brow = glm::mix(_talk_brow, _talk_brow_target, follow);
    _talk_tilt = glm::mix(_talk_tilt, _talk_tilt_target, settle);
    _talk_away = glm::mix(_talk_away, _talk_away_target, settle);
    _talk_settle = glm::mix(_talk_settle, _talk_settle_target, settle);
}

void FaceAnimator::_apply_quiver()
{
    static constexpr float SWELL_RATE = 0.5f;
    static constexpr float SWELL_MIN = 0.25f;
    const float t = (float)_time;
    const float swell = glm::mix(SWELL_MIN, 1.0f, glm::smoothstep(-0.3f, 0.5f, glm::simplex(vec2(t * SWELL_RATE, 60.0f))));
    for (size_t q = 0; q < _quiver_weights.size(); ++q) {
        const ExpressionQuiver& e = EXPRESSION_QUIVERS[q];
        const float level = _expression_levels[e.expression] * swell;
        if (level < 1e-3f) continue;
        const float shake = level * (0.5f + 0.5f * glm::simplex(vec2(t * e.rate, 70.0f + 7.0f * (float)q)));
        for (size_t i = 0; i < weights.size(); ++i) weights[i] += _quiver_weights[q][i] * shake;
    }
}

void FaceAnimator::_apply_mouth()
{
    for (size_t i = 0; i < weights.size(); ++i) {
        const float keep = _mouth_keep[i] == TALK_KEEP_MOUTH ? TALK_KEEP_MOUTH * (1.0f - _talk_closure) : _mouth_keep[i];
        weights[i] = glm::clamp(weights[i] * glm::mix(1.0f, keep, _talk_level) + _mouth[i] * _talk_level, 0.0f, MAX_WEIGHT);
    }
}

void FaceAnimator::_blend_expressions(float p_dt)
{
    const float blend = 1.0f - std::exp(-p_dt * EXPRESSION_RATE);
    for (uint32_t e = 0; e < EXPRESSION_COUNT; ++e) {
        float& level = _expression_levels[e];
        level = glm::mix(level, e == expression ? 1.0f : 0.0f, blend);
        for (size_t i = 0; i < weights.size(); ++i) weights[i] += _expression_weights[e][i] * level;
    }
}

void FaceAnimator::_update_gaze(float p_dt, const vec2& p_look)
{
    _next_saccade -= p_dt;
    if (_next_saccade < 0.0f) {
        _next_saccade = _range(0.35f, 1.9f);
        const bool away = _range(0.0f, 1.0f) < 0.1f;
        _saccade.x = away ? _range(-0.22f, 0.22f) : _range(-0.022f, 0.022f);
        _saccade.y = away ? _range(-0.1f, 0.12f) : _range(-0.014f, 0.014f);
        if (away && _blink < 0.0f && _range(0.0f, 1.0f) < 0.5f) _blink = 0.0f;
    }

    const vec2 away = vec2(0.24f * _talk_away, 0.10f * std::abs(_talk_away)) * _talk_level;
    const vec2 gaze = glm::clamp(p_look + _saccade + away, vec2(-0.55f, -0.35f), vec2(0.55f, 0.4f));
    _eye = glm::mix(_eye, gaze, 1.0f - std::exp(-p_dt * 45.0f));
}

void FaceAnimator::pose(float p_dt, const vec2& p_look)
{
    _update_gaze(p_dt, p_look);
    const float ripple = _laugh_ripple * _expression_levels[LAUGH] * (1.0f - 0.6f * _talk_level);
    const float stress = _talk_stress * _talk_level;
    const float brow = _talk_brow * _talk_level;
    float rolled = 0.0f;
    float yaw = 0.0f;
    vec2 roll(0.0f);
    vec2 lid(0.18f * motion.laugh);
    for (const ExpressionEyes& e : EXPRESSION_EYES) {
        const float level = _expression_levels[e.expression];
        rolled += level;
        yaw += e.yaw * level;
        roll += e.roll * level;
        lid += e.lid * level;
    }
    const float turn = _roll_progress(p_dt) * glm::pi<float>();
    for (const ExpressionRoll& e : EXPRESSION_ROLLS) {
        const float level = _expression_levels[e.expression];
        const float lift = std::sin(turn) * level;
        rolled += lift;
        yaw -= e.yaw * std::sin(2.0f * turn) * level;
        roll += vec2(e.up * lift);
    }
    const vec2 look = _eye * (1.0f - rolled);
    eyes[0] = vec2(look.y - roll.x, look.x + yaw - 0.004f);
    eyes[1] = vec2(look.y - roll.y, look.x + yaw + 0.004f);

    const float blink = _blink_amount(p_dt);
    const float open = 1.0f - blink;
    const float follow = glm::clamp(_eye.y * 0.55f, -0.12f, 0.25f) * (1.0f - rolled);
    std::fill(weights.begin(), weights.end(), 0.0f);
    _blend_expressions(p_dt);
    const float neutral = _expression_levels[NEUTRAL];
    for (uint32_t side = 0; side < 2; ++side) {
        const float close = glm::clamp(blink + open * (std::max(follow, 0.0f) + 0.04f + lid[side] + _spasm[side]), 0.0f, 1.0f);
        _scale(EYE_WIDE_L, side, open);
        _scale(EYE_SQUINT_L, side, 1.0f - 0.7f * blink);
        _add(BLINK_L, side, close);
        _add(BLINK_FIX_L, side, 4.0f * close * (1.0f - close));
        _add(EYE_WIDE_L, side, std::max(-follow, 0.0f) * open);
        _add(EYE_SQUINT_L, side, SMILE * 0.22f * open * neutral);
        _add(EYE_SQUINT_L, side, 0.6f * _spasm[side] * open);
        _add(EYE_SQUINT_L, side, 0.22f * motion.laugh * open);
        _add(SMILE_L, side, 0.22f * motion.laugh);
        _add(CHEEK_SQUINT_L, side, 0.7f * _spasm[side]);
        _add(NOSE_SNEER_L, side, 0.4f * _spasm[side]);
        _add(SMILE_L, side, (SMILE * (1.0f + 0.25f * _noise(0.11f, 20.0f)) + (side == 0 ? 0.05f : 0.0f)) * neutral);
        _add(BROW_OUTER_L, side, 0.22f * _noise(0.16f, 31.0f) + 0.2f * stress + 0.45f * std::max(brow, 0.0f));
        _add(BROW_INNER_L, side, 0.18f * _noise(0.13f, 37.0f) + 0.15f * stress + 0.3f * std::max(brow, 0.0f));
        _add(BROW_DOWN_L, side, 0.45f * std::max(-brow, 0.0f));
    }
    _add(JAW_OPEN, 0, 0.20f * motion.laugh + 0.12f * ripple);
    _apply_breathing();
    _apply_quiver();
    _apply_mouth();
    _update_skin(p_dt);
}

void FaceAnimator::_apply_breathing()
{
    const float effort = breathing.effort * (1.0f - 0.7f * _talk_level);
    const float exhale = 1.0f - breathing.inhale;
    _add(JAW_OPEN, 0, effort * (0.05f + 0.13f * exhale));
    for (uint32_t side = 0; side < 2; ++side) {
        _add(NOSE_SNEER_L, side, 0.14f * effort * breathing.inhale);
        _add(BROW_INNER_L, side, 0.08f * effort * breathing.inhale);
    }
}

float FaceAnimator::_shape_level(Shape p_left) const
{
    const auto weight = [&](uint32_t p_side) { return shapes[p_left + p_side] == NO_SHAPE ? 0.0f : weights[shapes[p_left + p_side]]; };
    return 0.5f * (weight(0) + weight(1));
}

void FaceAnimator::_update_skin(float p_dt)
{
    float amount = 0.0f;
    for (const ExpressionBlush& e : EXPRESSION_BLUSH) if (e.expression == expression) amount = e.amount;
    blush = glm::mix(blush, amount, 1.0f - std::exp(-p_dt * BLUSH_RATE));

    const auto crease = [](float p_level) { return glm::smoothstep(0.18f, 0.95f, p_level); };
    const float lift = 0.65f * _shape_level(BROW_INNER_L) + 0.65f * _shape_level(BROW_OUTER_L);
    const float furrow = _shape_level(BROW_DOWN_L) + 0.25f * _shape_level(NOSE_SNEER_L);
    const float smile = 0.95f * _shape_level(SMILE_L) + 0.3f * _shape_level(EYE_SQUINT_L);
    const float squeeze = std::max(_shape_level(CHEEK_SQUINT_L), 0.8f * _shape_level(NOSE_SNEER_L) + 0.5f * _shape_level(EYE_SQUINT_L));
    wrinkles = glm::vec3(crease(lift), crease(furrow), crease(std::max(smile, squeeze)));
}

}
