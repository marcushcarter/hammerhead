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
    "clavicle.L", "clavicle.R",
    "eye.L", "eye.R",
};
static_assert(std::size(JOINT_NAMES) == CharacterIdle::JOINT_COUNT);

static constexpr float LINE_BEAT = 0.5f;
static constexpr float LINE_WAIT = 0.4f;
static constexpr float LEG_NARROW = 0.05f;

struct SpokenLine { FaceAnimator::Expression expression; const char* text; };

static constexpr SpokenLine SPOKEN_LINES[] = {
    { FaceAnimator::NEUTRAL, "So, what are we doing today?" },
    { FaceAnimator::NEUTRAL, "I think it might rain tomorrow." },
    { FaceAnimator::NEUTRAL, "Give me a minute, I'm almost ready." },
    { FaceAnimator::NEUTRAL, "Did you hear that, or was it only me?" },
    { FaceAnimator::SMILING, "It's so good to see you again." },
    { FaceAnimator::SMILING, "Today is going to be a great day." },
    { FaceAnimator::SMILING, "I made this for you." },
    { FaceAnimator::LAUGH, "Stop it, I can't breathe!" },
    { FaceAnimator::LAUGH, "That was the worst joke I ever heard." },
    { FaceAnimator::LAUGH, "Wait, wait, tell it again!" },
    { FaceAnimator::SAD, "I really thought you would remember." },
    { FaceAnimator::SAD, "It's fine. I'm used to it." },
    { FaceAnimator::SAD, "I just miss how things were." },
    { FaceAnimator::CRY, "Please don't go." },
    { FaceAnimator::CRY, "I tried so hard." },
    { FaceAnimator::CRY, "I don't want to do this anymore." },
    { FaceAnimator::SURPRISE, "Wait, that was today?" },
    { FaceAnimator::SURPRISE, "No way, you actually did it!" },
    { FaceAnimator::SURPRISE, "Where did you come from?" },
    { FaceAnimator::ANGER, "I told you NOT to do that." },
    { FaceAnimator::ANGER, "We had a deal." },
    { FaceAnimator::ANGER, "Don't walk away from me." },
    { FaceAnimator::RAGE, "Who touched my coffee?" },
    { FaceAnimator::RAGE, "I have had enough of this!" },
    { FaceAnimator::RAGE, "Say that again. I dare you." },
    { FaceAnimator::EYE_ROLL, "Oh, please. You call that a plan?" },
    { FaceAnimator::EYE_ROLL, "I expected nothing, and you still let me down." },
    { FaceAnimator::EYE_ROLL, "How very brave of you." },
    { FaceAnimator::EYE_ROLL, "Oh great, this story again." },
    { FaceAnimator::EYE_ROLL, "Sure, because that worked so well last time." },
    { FaceAnimator::EYE_ROLL, "Wow, what a shock." },
    { FaceAnimator::DISGUST, "Ugh, what is that smell?" },
    { FaceAnimator::DISGUST, "You are not going to eat that, are you?" },
    { FaceAnimator::DISGUST, "Get it away from me." },
    { FaceAnimator::THINK, "Hmm, something is missing here..." },
    { FaceAnimator::THINK, "What if we try it the other way?" },
    { FaceAnimator::THINK, "Now where did I put my keys?" },
    { FaceAnimator::FLIRTY, "Well, hello there." },
    { FaceAnimator::FLIRTY, "Maybe we should watch it together." },
    { FaceAnimator::FLIRTY, "You clean up pretty well." },
    { FaceAnimator::PLEASURE, "Harder! Faster! Yes!" },
    { FaceAnimator::PLEASURE, "Mmmmm" },
    { FaceAnimator::PLEASURE, "Uuhhh" },
    { FaceAnimator::PLEASURE, "Yeess" },
    { FaceAnimator::HEAVY_BREATHING, "Hold on, let me catch my breath." },
    { FaceAnimator::HEAVY_BREATHING, "I ran the whole way here." },
    { FaceAnimator::HEAVY_BREATHING, "Did we lose them?" },
};

static constexpr CharacterIdle::Joint REQUIRED[] = { CharacterIdle::HEAD, CharacterIdle::EYE_L, CharacterIdle::EYE_R };

static quat _axes(float p_x, float p_y, float p_z)
{
    return glm::angleAxis(p_y, vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(p_x, vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(p_z, vec3(0.0f, 0.0f, 1.0f));
}

static quat _joint_rotation(const mat4& p_global)
{
    const glm::mat3 m(p_global);
    return glm::normalize(glm::quat_cast(glm::mat3(glm::normalize(m[0]), glm::normalize(m[1]), glm::normalize(m[2]))));
}

static glm::mat3 _hand_frame(const vec3& p_fingers, const vec3& p_across)
{
    const vec3 fingers = glm::normalize(p_fingers);
    const vec3 across = glm::normalize(p_across - fingers * glm::dot(p_across, fingers));
    return glm::mat3(fingers, across, glm::cross(fingers, across));
}

void CharacterIdle::_build_stance(const Skeleton& p_skeleton)
{
    _stance = p_skeleton.rest;
    const quat none(1.0f, 0.0f, 0.0f, 0.0f);
    const auto turn = [&](int32_t p_joint, const quat& p_rotation) {
        if (p_joint == SKELETON_NO_JOINT) return;
        const int32_t parent = p_skeleton.parents[p_joint];
        const quat basis = parent == SKELETON_NO_JOINT ? none : _joint_rotation(_global[parent]);
        _stance[p_joint].rotation = glm::normalize(glm::conjugate(basis) * p_rotation * basis * p_skeleton.rest[p_joint].rotation);
    };

    for (const float side : { 1.0f, -1.0f }) {
        const std::string suffix = side > 0.0f ? ".L" : ".R";
        const auto find = [&](const std::string& p_name) { return p_skeleton.find(p_name + suffix); };
        const auto at = [&](int32_t p_joint) { return vec3(_global[p_joint][3]); };

        turn(find("upperleg01"), _axes(0.0f, 0.0f, -side * LEG_NARROW));
        turn(find("foot"), _axes(0.0f, 0.0f, side * LEG_NARROW));

        const int32_t upper = find("upperarm01");
        const int32_t lower = find("lowerarm01");
        const int32_t lower_twist = find("lowerarm02");
        const int32_t wrist = find("wrist");
        const int32_t index = find("finger2-1");
        const int32_t middle = find("finger3-1");
        const int32_t little = find("finger5-1");
        const int32_t needed[] = { upper, lower, lower_twist, wrist, index, middle, little };
        if (std::ranges::find(needed, SKELETON_NO_JOINT) != std::end(needed)) continue;

        const vec3 upper_rest = at(lower) - at(upper);
        const vec3 lower_rest = at(wrist) - at(lower);
        const vec3 hand_rest = at(middle) - at(wrist);
        const vec3 across_rest = at(index) - at(little);
        if (glm::length(upper_rest) < 1e-6f || glm::length(lower_rest) < 1e-6f || glm::length(glm::cross(hand_rest, across_rest)) < 1e-9f) continue;

        const vec3 lower_dir = glm::normalize(vec3(side * 0.17f, -1.0f, side > 0.0f ? 0.24f : 0.30f));
        const quat upper_turn(glm::normalize(upper_rest), glm::normalize(vec3(side * 0.27f, -1.0f, -0.05f)));
        const quat lower_turn = quat(glm::normalize(upper_turn * lower_rest), lower_dir) * upper_turn;
        const glm::mat3 hand_pose = _hand_frame(vec3(side * 0.06f, -1.0f, 0.16f), vec3(side * -0.35f, 0.0f, 1.0f));
        const quat hand_turn = glm::normalize(glm::quat_cast(hand_pose * glm::transpose(_hand_frame(hand_rest, across_rest))));

        quat twist = hand_turn * glm::conjugate(lower_turn);
        const vec3 along = lower_dir * glm::dot(vec3(twist.x, twist.y, twist.z), lower_dir);
        twist = glm::normalize(quat(twist.w, along.x, along.y, along.z));
        const quat twist_turn = glm::slerp(none, twist, 0.5f) * lower_turn;

        const int32_t shoulder = find("shoulder01");
        const quat shoulder_turn = shoulder == SKELETON_NO_JOINT ? none : glm::slerp(none, upper_turn, 0.25f);
        turn(shoulder, shoulder_turn);
        turn(upper, glm::conjugate(shoulder_turn) * upper_turn);
        turn(lower, glm::conjugate(upper_turn) * lower_turn);
        turn(lower_twist, glm::conjugate(lower_turn) * twist_turn);
        turn(wrist, glm::conjugate(twist_turn) * hand_turn);

        const vec3 curl_axis = glm::normalize(across_rest);
        for (int finger = 2; finger <= 5; ++finger) {
            const quat curl = glm::angleAxis(-side * (0.06f + 0.03f * (float)(finger - 2)), curl_axis);
            for (int bone = 1; bone <= 3; ++bone) turn(find("finger" + std::to_string(finger) + "-" + std::to_string(bone)), curl);
        }
    }
}

bool CharacterIdle::bind(const Skeleton& p_skeleton, const std::vector<std::string>& p_shapes)
{
    ready = false;
    local.clear();
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) joints[i] = p_skeleton.find(JOINT_NAMES[i]);
    for (Joint j : REQUIRED) if (joints[j] == SKELETON_NO_JOINT) return false;

    face.bind(p_shapes);
    _next_expression = 0.0f;
    _stop_line();
    return fit(p_skeleton);
}

bool CharacterIdle::fit(const Skeleton& p_skeleton)
{
    ready = false;
    _global.resize(p_skeleton.joint_count());
    p_skeleton.globals(p_skeleton.rest.data(), _global.data());
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) {
        parent_rotation[i] = quat(1.0f, 0.0f, 0.0f, 0.0f);
        const int32_t parent = joints[i] == SKELETON_NO_JOINT ? SKELETON_NO_JOINT : p_skeleton.parents[joints[i]];
        if (parent == SKELETON_NO_JOINT) continue;
        parent_rotation[i] = _joint_rotation(_global[parent]);
    }

    const auto at = [&](Joint p_joint) { return vec3(_global[joints[p_joint]][3]); };
    rest_eyes = (at(EYE_L) + at(EYE_R)) * 0.5f;
    scale = glm::length(at(EYE_L) - at(EYE_R)) / EYE_SPACING;
    if (scale < 1e-4f) return false;

    _build_stance(p_skeleton);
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

void CharacterIdle::_next_line()
{
    std::vector<const char*> lines;
    for (const SpokenLine& l : SPOKEN_LINES) if (l.expression == face.expression && l.text != _last_line) lines.push_back(l.text);
    if (lines.empty()) lines.push_back(_last_line ? _last_line : SPOKEN_LINES[0].text);
    caption = _last_line = lines[std::uniform_int_distribution<size_t>(0, lines.size() - 1)(face.random)];
    face.say(SpeechTrack::from_text(caption, face.random));
}

void CharacterIdle::_stop_line()
{
    face.stop();
    caption = nullptr;
    _line_wait = LINE_WAIT;
}

void CharacterIdle::_drive_speech(float p_dt)
{
    face.talking = talking && face.has_mouth;
    if (!face.talking || _line_expression != face.expression) _stop_line();
    _line_expression = face.expression;
    if (!face.talking) return;

    if (face.speech.empty()) {
        if ((_line_wait -= p_dt) <= 0.0f) _next_line();
    } else if ((face.speech_time += p_dt) >= face.speech.end) {
        _next_line();
    }
}

void CharacterIdle::_choose_expression(float p_dt)
{
    _next_expression -= p_dt;
    if (!cycle_expressions) {
        face.expression = chosen_expression;
        _next_expression = 0.0f;
        return;
    }
    const bool line_done = !face.speech.empty() && face.speech_time >= face.speech.speech_end + LINE_BEAT;
    if (face.talking ? !line_done : _next_expression > 0.0f) return;
    const uint32_t step = std::uniform_int_distribution<uint32_t>(1, FaceAnimator::EXPRESSION_COUNT - 1)(face.random);
    face.expression = (FaceAnimator::Expression)((face.expression + step) % FaceAnimator::EXPRESSION_COUNT);
    _next_expression = std::uniform_real_distribution<float>(EXPRESSION_HOLD_MIN, EXPRESSION_HOLD_MAX)(face.random);
}

float CharacterIdle::_head_turn(float p_dt)
{
    if (!turn_head && _turn_time == 0.0f) return 0.0f;
    _turn_time += p_dt;
    if (_turn_time >= TURN_PERIOD) _turn_time = turn_head ? _turn_time - TURN_PERIOD : 0.0f;
    const auto ease = [this](float p_start) { return glm::smoothstep(p_start, p_start + TURN_EASE, _turn_time); };
    return TURN_ANGLE * (ease(0.2f) - 2.0f * ease(1.5f) + ease(3.0f));
}

void CharacterIdle::update(const Skeleton& p_skeleton, float p_dt, const vec3& p_camera)
{
    if (!ready) return;
    const float dt = std::clamp(p_dt, 0.0f, MAX_STEP);
    _time += dt;
    const float t = (float)_time;
    const auto noise = [t](float p_rate, float p_seed) { return glm::simplex(vec2(t * p_rate, p_seed)); };

    local = _stance;
    _drive_speech(dt);
    face.advance(dt);
    const float shrug = 0.030f * face.motion.shake + 0.010f * face.motion.laugh;
    const float breath = face.breathing.chest;
    const float slump = 0.045f * face.breathing.effort;
    _turn(p_skeleton, SPINE_LOWER, _axes(slump - 0.01f * breath - 0.025f * face.motion.laugh + 0.010f * face.motion.shake, 0.0f, 0.008f * noise(0.12f, 3.0f)));
    _turn(p_skeleton, SPINE_UPPER, _axes(-0.008f * breath + 0.01f * noise(0.1f, 9.0f) + 0.018f * face.motion.shake, 0.012f * noise(0.09f, 5.0f), 0.0f));
    _turn(p_skeleton, CLAVICLE_L, _axes(0.0f, 0.0f, 0.018f * breath + shrug));
    _turn(p_skeleton, CLAVICLE_R, _axes(0.0f, 0.0f, -0.018f * breath - shrug));

    p_skeleton.globals(local.data(), _global.data());
    const vec3 eyes = vec3(_global[joints[EYE_L]][3] + _global[joints[EYE_R]][3]) * 0.5f;
    vec2 want(0.0f);
    if (const vec3 d = p_camera - eyes; glm::length(d) > 1e-4f) {
        const vec3 dir = glm::normalize(d);
        want = glm::clamp(vec2(std::atan2(dir.x, dir.z), -std::asin(glm::clamp(dir.y, -1.0f, 1.0f))), vec2(-1.0f, -0.5f), vec2(1.0f, 0.5f));
    }

    _head = glm::mix(_head, want * 0.72f, 1.0f - std::exp(-dt * 3.2f));
    const vec2 head = _head + vec2(_head_turn(dt), 0.0f) + vec2(0.035f * noise(0.17f, 1.0f) + 0.012f * noise(0.5f, 7.0f), 0.022f * noise(0.2f, 2.0f) + face.motion.pitch);
    const float tilt = 0.035f * noise(0.13f, 4.0f) + 0.02f + face.motion.tilt;
    _turn(p_skeleton, NECK_LOWER, _axes(head.y * 0.2f, head.x * 0.2f, tilt * 0.3f));
    _turn(p_skeleton, NECK_MIDDLE, _axes(head.y * 0.2f, head.x * 0.2f, tilt * 0.2f));
    _turn(p_skeleton, NECK_UPPER, _axes(head.y * 0.15f, head.x * 0.15f, 0.0f));
    _turn(p_skeleton, HEAD, _axes(head.y * 0.45f, head.x * 0.45f, tilt * 0.5f));

    face.pose(dt, want - head);
    _turn(p_skeleton, EYE_L, _axes(face.eyes[0].x, face.eyes[0].y, 0.0f));
    _turn(p_skeleton, EYE_R, _axes(face.eyes[1].x, face.eyes[1].y, 0.0f));
    _choose_expression(dt);
}

}
