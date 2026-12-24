#include <editor/documents/mesh/character_idle.h>
#include <glm/gtc/noise.hpp>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace hh {

using glm::quat;
using glm::vec2;

static constexpr const char* JOINT_NAMES[] = {
    "spine02", "spine01",
    "neck01", "neck02", "neck03", "head",
    "clavicle.L", "clavicle.R", "shoulder01.L", "shoulder01.R", "upperarm01.L", "upperarm01.R", "lowerarm01.L", "lowerarm01.R",
    "eye.L", "eye.R",
};
static_assert(std::size(JOINT_NAMES) == CharacterIdle::JOINT_COUNT);

static constexpr const char* SHAPE_NAMES[] = {
    "eyeBlinkLeft", "eyeBlinkRight", "blinkFixLeft", "blinkFixRight", "eyeWideLeft", "eyeWideRight", "eyeSquintLeft", "eyeSquintRight",
    "mouthSmileLeft", "mouthSmileRight", "browOuterUpLeft", "browOuterUpRight", "browInnerUpLeft", "browInnerUpRight",
};
static_assert(std::size(SHAPE_NAMES) == CharacterIdle::SHAPE_COUNT);

struct ExpressionShape { CharacterIdle::Expression expression; const char* shape; float weight; };

static constexpr ExpressionShape EXPRESSION_SHAPES[] = {
    { CharacterIdle::SMILING, "mouthSmileLeft", 0.55f }, { CharacterIdle::SMILING, "mouthSmileRight", 0.50f }, { CharacterIdle::SMILING, "cheekSquintLeft", 0.45f },
    { CharacterIdle::SMILING, "cheekSquintRight", 0.42f }, { CharacterIdle::SMILING, "eyeSquintLeft", 0.18f }, { CharacterIdle::SMILING, "eyeSquintRight", 0.18f },
    { CharacterIdle::SMILING, "mouthDimpleLeft", 0.20f }, { CharacterIdle::SMILING, "mouthDimpleRight", 0.16f }, { CharacterIdle::SMILING, "browOuterUpLeft", 0.08f },
    { CharacterIdle::LAUGH, "mouthSmileLeft", 0.80f }, { CharacterIdle::LAUGH, "mouthSmileRight", 0.78f }, { CharacterIdle::LAUGH, "jawOpen", 0.46f },
    { CharacterIdle::LAUGH, "cheekSquintLeft", 0.80f }, { CharacterIdle::LAUGH, "cheekSquintRight", 0.80f }, { CharacterIdle::LAUGH, "eyeSquintLeft", 0.55f },
    { CharacterIdle::LAUGH, "eyeSquintRight", 0.55f }, { CharacterIdle::LAUGH, "mouthUpperUpLeft", 0.28f }, { CharacterIdle::LAUGH, "mouthUpperUpRight", 0.28f },
    { CharacterIdle::LAUGH, "browInnerUp", 0.15f }, { CharacterIdle::LAUGH, "noseSneerLeft", 0.12f }, { CharacterIdle::LAUGH, "noseSneerRight", 0.12f },
    { CharacterIdle::SAD, "browInnerUp", 0.80f }, { CharacterIdle::SAD, "mouthFrownLeft", 0.50f }, { CharacterIdle::SAD, "mouthFrownRight", 0.52f },
    { CharacterIdle::SAD, "mouthShrugLower", 0.35f }, { CharacterIdle::SAD, "eyeSquintLeft", 0.15f }, { CharacterIdle::SAD, "eyeSquintRight", 0.15f },
    { CharacterIdle::SAD, "browDownLeft", 0.12f }, { CharacterIdle::SAD, "browDownRight", 0.12f },
    { CharacterIdle::SURPRISE, "browInnerUp", 0.75f }, { CharacterIdle::SURPRISE, "browOuterUpLeft", 0.75f }, { CharacterIdle::SURPRISE, "browOuterUpRight", 0.75f },
    { CharacterIdle::SURPRISE, "eyeWideLeft", 0.60f }, { CharacterIdle::SURPRISE, "eyeWideRight", 0.60f }, { CharacterIdle::SURPRISE, "jawOpen", 0.27f },
    { CharacterIdle::SURPRISE, "mouthFunnel", 0.20f },
    { CharacterIdle::ANGER, "browDownLeft", 0.90f }, { CharacterIdle::ANGER, "browDownRight", 0.92f }, { CharacterIdle::ANGER, "eyeSquintLeft", 0.40f },
    { CharacterIdle::ANGER, "eyeSquintRight", 0.40f }, { CharacterIdle::ANGER, "noseSneerLeft", 0.40f }, { CharacterIdle::ANGER, "noseSneerRight", 0.42f },
    { CharacterIdle::ANGER, "mouthPressLeft", 0.50f }, { CharacterIdle::ANGER, "mouthPressRight", 0.50f }, { CharacterIdle::ANGER, "mouthFrownLeft", 0.25f },
    { CharacterIdle::ANGER, "mouthFrownRight", 0.25f }, { CharacterIdle::ANGER, "jawForward", 0.15f },
    { CharacterIdle::DISGUST, "noseSneerLeft", 0.85f }, { CharacterIdle::DISGUST, "noseSneerRight", 0.70f }, { CharacterIdle::DISGUST, "mouthUpperUpLeft", 0.42f },
    { CharacterIdle::DISGUST, "mouthUpperUpRight", 0.28f }, { CharacterIdle::DISGUST, "browDownLeft", 0.45f }, { CharacterIdle::DISGUST, "browDownRight", 0.40f },
    { CharacterIdle::DISGUST, "mouthFrownLeft", 0.30f }, { CharacterIdle::DISGUST, "mouthFrownRight", 0.30f }, { CharacterIdle::DISGUST, "eyeSquintLeft", 0.40f },
    { CharacterIdle::DISGUST, "eyeSquintRight", 0.35f },
    { CharacterIdle::THINK, "browDownLeft", 0.35f }, { CharacterIdle::THINK, "browOuterUpRight", 0.50f }, { CharacterIdle::THINK, "mouthLeft", 0.28f },
    { CharacterIdle::THINK, "mouthPressLeft", 0.35f }, { CharacterIdle::THINK, "mouthPressRight", 0.25f }, { CharacterIdle::THINK, "eyeSquintLeft", 0.25f },
    { CharacterIdle::THINK, "mouthPucker", 0.12f },
    { CharacterIdle::FLIRTY, "mouthSmileLeft", 0.62f }, { CharacterIdle::FLIRTY, "mouthSmileRight", 0.28f }, { CharacterIdle::FLIRTY, "eyeSquintLeft", 0.30f },
    { CharacterIdle::FLIRTY, "eyeSquintRight", 0.38f }, { CharacterIdle::FLIRTY, "browOuterUpLeft", 0.50f }, { CharacterIdle::FLIRTY, "browDownRight", 0.12f },
    { CharacterIdle::FLIRTY, "mouthPucker", 0.10f },   
    
    { CharacterIdle::PLEASURE, "browInnerUp", 0.12f }, { CharacterIdle::PLEASURE, "jawOpen", 0.08f },
    { CharacterIdle::PLEASURE, "jawOpen", 0.14f }, { CharacterIdle::PLEASURE, "mouthFunnel", 0.14f }, { CharacterIdle::PLEASURE, "mouthPucker", 0.12f },
    { CharacterIdle::PLEASURE, "mouthUpperUpLeft", 0.20f }, { CharacterIdle::PLEASURE, "mouthUpperUpRight", 0.20f },
    { CharacterIdle::PLEASURE, "mouthLowerDownLeft", 0.10f }, { CharacterIdle::PLEASURE, "mouthLowerDownRight", 0.10f },
};

struct ExpressionEyes { CharacterIdle::Expression expression; vec2 roll; vec2 lid; float yaw = 0.0f; };

static constexpr ExpressionEyes EXPRESSION_EYES[] = {
    { CharacterIdle::DISGUST, vec2(0.0f), vec2(0.08f), 0.40f },
    { CharacterIdle::PLEASURE, vec2(0.48f, 0.30f), vec2(0.44f, 0.28f) },
};

const std::array<const char*, CharacterIdle::EXPRESSION_COUNT> CharacterIdle::EXPRESSION_NAMES = {
    "Neutral", "Smile", "Laugh", "Sad", "Surprise", "Anger", "Disgust", "Think", "Flirty", "Pleasure",
};

static constexpr CharacterIdle::Joint REQUIRED[] = { CharacterIdle::HEAD, CharacterIdle::EYE_L, CharacterIdle::EYE_R };

static quat _axes(float p_x, float p_y, float p_z)
{
    return glm::angleAxis(p_y, vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(p_x, vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(p_z, vec3(0.0f, 0.0f, 1.0f));
}

float CharacterIdle::_range(float p_min, float p_max)
{
    return std::uniform_real_distribution<float>(p_min, p_max)(_random);
}

bool CharacterIdle::bind(const Skeleton& p_skeleton, const std::vector<std::string>& p_shapes)
{
    ready = false;
    local.clear();
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) joints[i] = p_skeleton.find(JOINT_NAMES[i]);
    for (Joint j : REQUIRED) if (joints[j] == SKELETON_NO_JOINT) return false;

    weights.assign(p_shapes.size(), 0.0f);
    for (uint32_t i = 0; i < SHAPE_COUNT; ++i) {
        const auto it = std::find(p_shapes.begin(), p_shapes.end(), SHAPE_NAMES[i]);
        shapes[i] = it == p_shapes.end() ? NO_SHAPE : (int32_t)(it - p_shapes.begin());
    }
    has_shapes = shapes[BLINK_L] != NO_SHAPE && shapes[BLINK_R] != NO_SHAPE;
    _bind_expressions(p_shapes);

    _global.resize(p_skeleton.joint_count());
    p_skeleton.globals(p_skeleton.rest.data(), _global.data());
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) {
        parent_rotation[i] = quat(1.0f, 0.0f, 0.0f, 0.0f);
        const int32_t parent = joints[i] == SKELETON_NO_JOINT ? SKELETON_NO_JOINT : p_skeleton.parents[joints[i]];
        if (parent == SKELETON_NO_JOINT) continue;
        const glm::mat3 m(_global[parent]);
        parent_rotation[i] = glm::normalize(glm::quat_cast(glm::mat3(glm::normalize(m[0]), glm::normalize(m[1]), glm::normalize(m[2]))));
    }

    const auto at = [&](Joint p_joint) { return vec3(_global[joints[p_joint]][3]); };
    rest_eyes = (at(EYE_L) + at(EYE_R)) * 0.5f;
    scale = glm::length(at(EYE_L) - at(EYE_R)) / EYE_SPACING;
    if (scale < 1e-4f) return false;

    const auto drop = [&](Joint p_upper, Joint p_lower, float p_side) {
        if (joints[p_upper] == SKELETON_NO_JOINT || joints[p_lower] == SKELETON_NO_JOINT) return quat(1.0f, 0.0f, 0.0f, 0.0f);
        const vec3 arm = at(p_lower) - at(p_upper);
        if (glm::length(arm) < 1e-6f) return quat(1.0f, 0.0f, 0.0f, 0.0f);
        return quat(glm::normalize(arm), glm::normalize(vec3(p_side * 0.2f, -1.0f, 0.02f)));
    };
    _arm_l = drop(UPPER_ARM_L, LOWER_ARM_L, 1.0f);
    _arm_r = drop(UPPER_ARM_R, LOWER_ARM_R, -1.0f);
    ready = true;
    return true;
}

void CharacterIdle::_turn(const Skeleton& p_skeleton, Joint p_joint, const quat& p_rotation)
{
    const int32_t j = joints[p_joint];
    if (j == SKELETON_NO_JOINT) return;
    const quat& parent = parent_rotation[p_joint];
    const quat inverse = glm::conjugate(parent);
    local[j].rotation = glm::normalize(inverse * p_rotation * parent * p_skeleton.rest[j].rotation);
}

void CharacterIdle::_bind_expressions(const std::vector<std::string>& p_shapes)
{
    has_expressions = false;
    _expression_levels.fill(0.0f);
    _expression_levels[NEUTRAL] = 1.0f;
    _expression = NEUTRAL;
    _next_expression = 0.0f;
    for (std::vector<float>& w : _expression_weights) w.assign(p_shapes.size(), 0.0f);

    for (const ExpressionShape& s : EXPRESSION_SHAPES) {
        std::vector<float>& target = _expression_weights[s.expression];
        const auto apply = [&](std::string_view p_name) {
            const auto it = std::find(p_shapes.begin(), p_shapes.end(), p_name);
            if (it == p_shapes.end()) return false;
            float& w = target[it - p_shapes.begin()];
            w = std::max(w, s.weight);
            has_expressions = true;
            return true;
        };
        const std::string_view name = s.shape;
        if (apply(name)) continue;
        bool sided = false;
        for (const std::string_view side : { std::string_view("Left"), std::string_view("Right") }) {
            if (!name.ends_with(side)) continue;
            sided = true;
            apply(name.substr(0, name.size() - side.size()));
        }
        if (sided) continue;
        apply(std::string(name) + "Left");
        apply(std::string(name) + "Right");
    }
}

vec2 CharacterIdle::_blend_expressions(float p_dt)
{
    if (!cycle_expressions) {
        _expression = chosen_expression;
        _next_expression = 0.0f;
    } else if ((_next_expression -= p_dt) <= 0.0f) {
        const uint32_t step = std::uniform_int_distribution<uint32_t>(1, EXPRESSION_COUNT - 1)(_random);
        _expression = (Expression)((_expression + step) % EXPRESSION_COUNT);
        _next_expression = _range(EXPRESSION_HOLD_MIN, EXPRESSION_HOLD_MAX);
    }

    const float blend = 1.0f - std::exp(-p_dt * EXPRESSION_RATE);
    for (uint32_t e = 0; e < EXPRESSION_COUNT; ++e) {
        float& level = _expression_levels[e];
        level = glm::mix(level, e == _expression ? 1.0f : 0.0f, blend);
        for (size_t i = 0; i < weights.size(); ++i) weights[i] += _expression_weights[e][i] * level;
    }
    return vec2(_expression_levels[NEUTRAL]);
}

void CharacterIdle::_scale(Shape p_left, uint32_t p_side, float p_factor)
{
    const int32_t shape = shapes[p_left + p_side];
    if (shape != NO_SHAPE) weights[shape] *= p_factor;
}

void CharacterIdle::_add(Shape p_left, uint32_t p_side, float p_weight)
{
    const int32_t shape = shapes[p_left + p_side];
    if (shape != NO_SHAPE) weights[shape] = glm::clamp(weights[shape] + p_weight, 0.0f, MAX_WEIGHT);
}

float CharacterIdle::_blink_amount(float p_dt)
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

void CharacterIdle::update(const Skeleton& p_skeleton, float p_dt, const vec3& p_camera)
{
    if (!ready) return;
    const float dt = std::clamp(p_dt, 0.0f, MAX_STEP);
    _time += dt;
    const float t = (float)_time;
    const auto noise = [t](float p_rate, float p_seed) { return glm::simplex(vec2(t * p_rate, p_seed)); };
    const quat none(1.0f, 0.0f, 0.0f, 0.0f);

    local = p_skeleton.rest;
    const float breath = std::sin(t * 1.45f);
    _turn(p_skeleton, SPINE_LOWER, _axes(-0.01f * breath, 0.0f, 0.008f * noise(0.12f, 3.0f)));
    _turn(p_skeleton, SPINE_UPPER, _axes(-0.008f * breath + 0.01f * noise(0.1f, 9.0f), 0.012f * noise(0.09f, 5.0f), 0.0f));
    _turn(p_skeleton, CLAVICLE_L, _axes(0.0f, 0.0f, 0.018f * breath));
    _turn(p_skeleton, CLAVICLE_R, _axes(0.0f, 0.0f, -0.018f * breath));
    _turn(p_skeleton, SHOULDER_L, glm::slerp(none, _arm_l, 0.25f));
    _turn(p_skeleton, SHOULDER_R, glm::slerp(none, _arm_r, 0.25f));
    _turn(p_skeleton, UPPER_ARM_L, glm::slerp(none, _arm_l, 0.75f));
    _turn(p_skeleton, UPPER_ARM_R, glm::slerp(none, _arm_r, 0.75f));
    _turn(p_skeleton, LOWER_ARM_L, _axes(-0.22f, 0.0f, 0.0f));
    _turn(p_skeleton, LOWER_ARM_R, _axes(-0.22f, 0.0f, 0.0f));

    p_skeleton.globals(local.data(), _global.data());
    const vec3 eyes = vec3(_global[joints[EYE_L]][3] + _global[joints[EYE_R]][3]) * 0.5f;
    vec2 want(0.0f);
    if (const vec3 d = p_camera - eyes; glm::length(d) > 1e-4f) {
        const vec3 dir = glm::normalize(d);
        want = glm::clamp(vec2(std::atan2(dir.x, dir.z), -std::asin(glm::clamp(dir.y, -1.0f, 1.0f))), vec2(-1.0f, -0.5f), vec2(1.0f, 0.5f));
    }

    _next_saccade -= dt;
    if (_next_saccade < 0.0f) {
        _next_saccade = _range(0.35f, 1.9f);
        const bool away = _range(0.0f, 1.0f) < 0.1f;
        _saccade.x = away ? _range(-0.22f, 0.22f) : _range(-0.022f, 0.022f);
        _saccade.y = away ? _range(-0.1f, 0.12f) : _range(-0.014f, 0.014f);
        if (away && _blink < 0.0f && _range(0.0f, 1.0f) < 0.5f) _blink = 0.0f;
    }

    _head = glm::mix(_head, want * 0.72f, 1.0f - std::exp(-dt * 3.2f));
    const vec2 head = _head + vec2(0.035f * noise(0.17f, 1.0f) + 0.012f * noise(0.5f, 7.0f), 0.022f * noise(0.2f, 2.0f));
    const float tilt = 0.035f * noise(0.13f, 4.0f) + 0.02f;
    const vec2 gaze = glm::clamp(want - head + _saccade, vec2(-0.55f, -0.35f), vec2(0.55f, 0.4f));
    _eye = glm::mix(_eye, gaze, 1.0f - std::exp(-dt * 45.0f));
    _turn(p_skeleton, NECK_LOWER, _axes(head.y * 0.2f, head.x * 0.2f, tilt * 0.3f));
    _turn(p_skeleton, NECK_MIDDLE, _axes(head.y * 0.2f, head.x * 0.2f, tilt * 0.2f));
    _turn(p_skeleton, NECK_UPPER, _axes(head.y * 0.15f, head.x * 0.15f, 0.0f));
    _turn(p_skeleton, HEAD, _axes(head.y * 0.45f, head.x * 0.45f, tilt * 0.5f));
    float rolled = 0.0f;
    float yaw = 0.0f;
    vec2 roll(0.0f);
    vec2 lid(0.0f);
    for (const ExpressionEyes& e : EXPRESSION_EYES) {
        const float level = _expression_levels[e.expression];
        rolled += level;
        yaw += e.yaw * level;
        roll += e.roll * level;
        lid += e.lid * level;
    }
    const vec2 look = _eye * (1.0f - rolled);
    _turn(p_skeleton, EYE_L, _axes(look.y - roll.x, look.x + yaw - 0.004f, 0.0f));
    _turn(p_skeleton, EYE_R, _axes(look.y - roll.y, look.x + yaw + 0.004f, 0.0f));

    const float blink = _blink_amount(dt);
    const float open = 1.0f - blink;
    const float follow = glm::clamp(_eye.y * 0.55f, -0.12f, 0.25f) * (1.0f - rolled);
    std::fill(weights.begin(), weights.end(), 0.0f);
    const vec2 neutral = _blend_expressions(dt);
    for (uint32_t side = 0; side < 2; ++side) {
        const float close = glm::clamp(blink + open * (std::max(follow, 0.0f) + 0.04f + lid[side]), 0.0f, 1.0f);
        _scale(EYE_WIDE_L, side, open);
        _scale(EYE_SQUINT_L, side, 1.0f - 0.7f * blink);
        _add(BLINK_L, side, close);
        _add(BLINK_FIX_L, side, 4.0f * close * (1.0f - close));
        _add(EYE_WIDE_L, side, std::max(-follow, 0.0f) * open);
        _add(EYE_SQUINT_L, side, SMILE * 0.22f * open * neutral.x);
        _add(SMILE_L, side, (SMILE * (1.0f + 0.25f * noise(0.11f, 20.0f)) + (side == 0 ? 0.05f : 0.0f)) * neutral.y);
        _add(BROW_OUTER_L, side, 0.22f * noise(0.16f, 31.0f));
        _add(BROW_INNER_L, side, 0.18f * noise(0.13f, 37.0f));
    }
}

}
