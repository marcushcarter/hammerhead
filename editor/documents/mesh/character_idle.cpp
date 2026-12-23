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
    "eye.L", "eye.R", "orbicularis03.L", "orbicularis03.R", "orbicularis04.L", "orbicularis04.R",
    "oculi01.L", "oculi01.R",
    "levator05.L", "levator05.R", "risorius03.L", "risorius03.R", "oris03.L", "oris03.R", "oris07.L", "oris07.R",
};
static_assert(std::size(JOINT_NAMES) == CharacterIdle::JOINT_COUNT);

static constexpr CharacterIdle::Joint REQUIRED[] = {
    CharacterIdle::HEAD, CharacterIdle::EYE_L, CharacterIdle::EYE_R, CharacterIdle::UPPER_LID_L, CharacterIdle::UPPER_LID_R,
};

struct FaceShape
{
    vec3 turn;
    vec3 offset;
};

static constexpr FaceShape LID_CLOSE = { vec3(0.68f, 0.003f, 0.03f), vec3(0.0f, 0.0f, 0.0008f) };
static constexpr FaceShape LID_WIDE = { vec3(-0.153f, 0.0f, -0.013f), vec3(0.0f) };
static constexpr FaceShape LID_SQUINT = { vec3(0.242f, 0.01f, 0.012f), vec3(0.0f) };
static constexpr FaceShape LOWER_LID_SQUINT = { vec3(-0.1f, 0.015f, -0.027f), vec3(0.0f) };
static constexpr FaceShape BROW_OUTER_UP = { vec3(0.133f, 0.043f, 0.184f), vec3(-0.00115f, 0.00317f, 0.00058f) };
static constexpr FaceShape BROW_INNER_UP = { vec3(-0.064f, -0.012f, -0.083f), vec3(0.00019f, 0.00129f, -0.00022f) };
static constexpr FaceShape CHEEK_SMILE = { vec3(-0.315f, 0.234f, -0.242f), vec3(0.00814f, 0.01642f, -0.00814f) };
static constexpr FaceShape MOUTH_CORNER_SMILE = { vec3(-0.019f, 0.007f, 0.023f), vec3(-0.00035f, -0.00101f, 0.0017f) };
static constexpr FaceShape UPPER_LIP_SMILE = { vec3(0.124f, -0.125f, 0.143f), vec3(-0.00138f, -0.00043f, -0.00031f) };
static constexpr FaceShape LOWER_LIP_SMILE = { vec3(-0.002f, -0.052f, -0.064f), vec3(-0.0024f, -0.0036f, 0.00076f) };

static quat _axes(float p_x, float p_y, float p_z)
{
    return glm::angleAxis(p_y, vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(p_x, vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(p_z, vec3(0.0f, 0.0f, 1.0f));
}

static quat _from_vector(const vec3& p_v)
{
    const float angle = glm::length(p_v);
    return angle > 1e-6f ? glm::angleAxis(angle, p_v / angle) : quat(1.0f, 0.0f, 0.0f, 0.0f);
}

static vec3 _mirror_turn(const vec3& p_v, bool p_right)
{
    return p_right ? vec3(p_v.x, -p_v.y, -p_v.z) : p_v;
}

static vec3 _mirror_offset(const vec3& p_v, bool p_right)
{
    return p_right ? vec3(-p_v.x, p_v.y, p_v.z) : p_v;
}

float CharacterIdle::_range(float p_min, float p_max)
{
    return std::uniform_real_distribution<float>(p_min, p_max)(_random);
}

bool CharacterIdle::bind(const Skeleton& p_skeleton)
{
    ready = false;
    local.clear();
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) joints[i] = p_skeleton.find(JOINT_NAMES[i]);
    for (Joint j : REQUIRED) if (joints[j] == SKELETON_NO_JOINT) return false;

    _global.resize(p_skeleton.joint_count());
    p_skeleton.globals(p_skeleton.rest.data(), _global.data());
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) {
        parent_rotation[i] = quat(1.0f, 0.0f, 0.0f, 0.0f);
        parent_scale[i] = 1.0f;
        const int32_t parent = joints[i] == SKELETON_NO_JOINT ? SKELETON_NO_JOINT : p_skeleton.parents[joints[i]];
        if (parent == SKELETON_NO_JOINT) continue;
        const glm::mat3 m(_global[parent]);
        parent_scale[i] = std::max(glm::length(m[0]), 1e-6f);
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

void CharacterIdle::_turn(const Skeleton& p_skeleton, Joint p_joint, const quat& p_rotation, const vec3& p_offset)
{
    const int32_t j = joints[p_joint];
    if (j == SKELETON_NO_JOINT) return;
    const quat& parent = parent_rotation[p_joint];
    const quat inverse = glm::conjugate(parent);
    local[j].rotation = glm::normalize(inverse * p_rotation * parent * p_skeleton.rest[j].rotation);
    local[j].translation = p_skeleton.rest[j].translation + inverse * p_offset * (scale / parent_scale[p_joint]);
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

    const float blink = _blink_amount(dt);
    const float eye_pitch = glm::mix(_eye.y, std::max(_eye.y, BLINK_EYE_PITCH), blink);
    const vec3 eye_offset(0.0f, 0.0f, -BLINK_EYE_RETREAT * blink);
    _turn(p_skeleton, EYE_L, _axes(eye_pitch, _eye.x - 0.004f, 0.0f), eye_offset);
    _turn(p_skeleton, EYE_R, _axes(eye_pitch, _eye.x + 0.004f, 0.0f), eye_offset);

    const float follow = glm::clamp(_eye.y * 0.55f, -0.12f, 0.25f);
    const float open = 1.0f - blink;
    const float close = glm::clamp(blink + open * (std::max(follow, 0.0f) + 0.04f), 0.0f, 1.0f);
    const float wide = std::max(-follow, 0.0f) * open;
    const float squint = SMILE * 0.22f * open;
    const float outer = std::max(0.0f, 0.22f * noise(0.16f, 31.0f));
    const float inner = std::max(0.0f, 0.18f * noise(0.13f, 37.0f));
    for (uint32_t side = 0; side < 2; ++side) {
        const bool right = side == 1;
        const auto shape = [&](Joint p_left, const vec3& p_turn, const vec3& p_offset) {
            _turn(p_skeleton, (Joint)(p_left + side), _from_vector(_mirror_turn(p_turn, right)), _mirror_offset(p_offset, right));
        };
        const float smile = SMILE * (1.0f + 0.25f * noise(0.11f, 20.0f)) + (right ? 0.0f : 0.05f);
        shape(UPPER_LID_L, LID_CLOSE.turn * close + LID_WIDE.turn * wide + LID_SQUINT.turn * (squint * (1.0f - close)), LID_CLOSE.offset * close);
        shape(LOWER_LID_L, LOWER_LID_SQUINT.turn * squint, vec3(0.0f));
        shape(BROW_L, BROW_OUTER_UP.turn * outer + BROW_INNER_UP.turn * inner, BROW_OUTER_UP.offset * outer + BROW_INNER_UP.offset * inner);
        shape(CHEEK_L, CHEEK_SMILE.turn * smile, CHEEK_SMILE.offset * smile);
        shape(MOUTH_CORNER_L, MOUTH_CORNER_SMILE.turn * smile, MOUTH_CORNER_SMILE.offset * smile);
        shape(UPPER_LIP_L, UPPER_LIP_SMILE.turn * smile, UPPER_LIP_SMILE.offset * smile);
        shape(LOWER_LIP_L, LOWER_LIP_SMILE.turn * smile, LOWER_LIP_SMILE.offset * smile);
    }
}

}
