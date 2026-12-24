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

static constexpr float LINE_BEAT = 0.5f;
static constexpr float LINE_WAIT = 0.4f;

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

bool CharacterIdle::bind(const Skeleton& p_skeleton, const std::vector<std::string>& p_shapes)
{
    ready = false;
    local.clear();
    for (uint32_t i = 0; i < JOINT_COUNT; ++i) joints[i] = p_skeleton.find(JOINT_NAMES[i]);
    for (Joint j : REQUIRED) if (joints[j] == SKELETON_NO_JOINT) return false;

    face.bind(p_shapes);
    _next_expression = 0.0f;
    _stop_line();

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

void CharacterIdle::update(const Skeleton& p_skeleton, float p_dt, const vec3& p_camera)
{
    if (!ready) return;
    const float dt = std::clamp(p_dt, 0.0f, MAX_STEP);
    _time += dt;
    const float t = (float)_time;
    const auto noise = [t](float p_rate, float p_seed) { return glm::simplex(vec2(t * p_rate, p_seed)); };
    const quat none(1.0f, 0.0f, 0.0f, 0.0f);

    local = p_skeleton.rest;
    _drive_speech(dt);
    face.advance(dt);
    const float shrug = 0.030f * face.motion.shake + 0.010f * face.motion.laugh;
    const float breath = face.breathing.chest;
    const float slump = 0.045f * face.breathing.effort;
    _turn(p_skeleton, SPINE_LOWER, _axes(slump - 0.01f * breath - 0.025f * face.motion.laugh + 0.010f * face.motion.shake, 0.0f, 0.008f * noise(0.12f, 3.0f)));
    _turn(p_skeleton, SPINE_UPPER, _axes(-0.008f * breath + 0.01f * noise(0.1f, 9.0f) + 0.018f * face.motion.shake, 0.012f * noise(0.09f, 5.0f), 0.0f));
    _turn(p_skeleton, CLAVICLE_L, _axes(0.0f, 0.0f, 0.018f * breath + shrug));
    _turn(p_skeleton, CLAVICLE_R, _axes(0.0f, 0.0f, -0.018f * breath - shrug));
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

    _head = glm::mix(_head, want * 0.72f, 1.0f - std::exp(-dt * 3.2f));
    const vec2 head = _head + vec2(0.035f * noise(0.17f, 1.0f) + 0.012f * noise(0.5f, 7.0f), 0.022f * noise(0.2f, 2.0f) + face.motion.pitch);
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
