#include <editor/documents/mesh/character_idle.h>
#include <glm/gtc/noise.hpp>
#include <algorithm>
#include <cmath>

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

void CharacterIdle::_set(Shape p_left, uint32_t p_side, float p_weight)
{
    const int32_t shape = shapes[p_left + p_side];
    if (shape != NO_SHAPE) weights[shape] = glm::clamp(p_weight, 0.0f, MAX_WEIGHT);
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
    _turn(p_skeleton, EYE_L, _axes(_eye.y, _eye.x - 0.004f, 0.0f));
    _turn(p_skeleton, EYE_R, _axes(_eye.y, _eye.x + 0.004f, 0.0f));

    const float blink = _blink_amount(dt);
    const float open = 1.0f - blink;
    const float follow = glm::clamp(_eye.y * 0.55f, -0.12f, 0.25f);
    const float close = glm::clamp(blink + open * (std::max(follow, 0.0f) + 0.04f), 0.0f, 1.0f);
    for (uint32_t side = 0; side < 2; ++side) {
        _set(BLINK_L, side, close);
        _set(BLINK_FIX_L, side, 4.0f * close * (1.0f - close));
        _set(EYE_WIDE_L, side, std::max(-follow, 0.0f) * open);
        _set(EYE_SQUINT_L, side, SMILE * 0.22f * open);
        _set(SMILE_L, side, SMILE * (1.0f + 0.25f * noise(0.11f, 20.0f)) + (side == 0 ? 0.05f : 0.0f));
        _set(BROW_OUTER_L, side, 0.22f * noise(0.16f, 31.0f));
        _set(BROW_INNER_L, side, 0.18f * noise(0.13f, 37.0f));
    }
}

}
