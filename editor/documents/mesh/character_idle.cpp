#include <editor/documents/mesh/character_idle.h>
#include <editor/documents/mesh/character_speech.h>
#include <glm/gtc/constants.hpp>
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
    "cheekSquintLeft", "cheekSquintRight", "noseSneerLeft", "noseSneerRight", "browDownLeft", "browDownRight", "jawOpen",
};
static_assert(std::size(SHAPE_NAMES) == CharacterIdle::SHAPE_COUNT);

struct ExpressionShape { CharacterIdle::Expression expression; const char* shape; float weight; };

static constexpr ExpressionShape EXPRESSION_SHAPES[] = {
    { CharacterIdle::SMILING, "mouthSmileLeft", 0.55f }, { CharacterIdle::SMILING, "mouthSmileRight", 0.50f }, { CharacterIdle::SMILING, "cheekSquintLeft", 0.45f },
    { CharacterIdle::SMILING, "cheekSquintRight", 0.42f }, { CharacterIdle::SMILING, "eyeSquintLeft", 0.18f }, { CharacterIdle::SMILING, "eyeSquintRight", 0.18f },
    { CharacterIdle::SMILING, "mouthDimpleLeft", 0.20f }, { CharacterIdle::SMILING, "mouthDimpleRight", 0.16f }, { CharacterIdle::SMILING, "browOuterUpLeft", 0.08f },
    { CharacterIdle::LAUGH, "mouthSmileLeft", 0.60f }, { CharacterIdle::LAUGH, "mouthSmileRight", 0.58f }, { CharacterIdle::LAUGH, "jawOpen", 0.08f },
    { CharacterIdle::LAUGH, "cheekSquintLeft", 0.80f }, { CharacterIdle::LAUGH, "cheekSquintRight", 0.80f }, { CharacterIdle::LAUGH, "eyeSquintLeft", 0.32f },
    { CharacterIdle::LAUGH, "eyeSquintRight", 0.32f }, { CharacterIdle::LAUGH, "mouthUpperUpLeft", 0.28f }, { CharacterIdle::LAUGH, "mouthUpperUpRight", 0.28f },
    { CharacterIdle::LAUGH, "browInnerUp", 0.15f }, { CharacterIdle::LAUGH, "noseSneerLeft", 0.12f }, { CharacterIdle::LAUGH, "noseSneerRight", 0.12f },
    { CharacterIdle::SAD, "browInnerUp", 0.80f }, { CharacterIdle::SAD, "mouthFrownLeft", 0.50f }, { CharacterIdle::SAD, "mouthFrownRight", 0.52f },
    { CharacterIdle::SAD, "mouthShrugLower", 0.35f }, { CharacterIdle::SAD, "eyeSquintLeft", 0.15f }, { CharacterIdle::SAD, "eyeSquintRight", 0.15f },
    { CharacterIdle::SAD, "browDownLeft", 0.12f }, { CharacterIdle::SAD, "browDownRight", 0.12f },
    { CharacterIdle::CRY, "browInnerUp", 0.95f }, { CharacterIdle::CRY, "browDownLeft", 0.25f }, { CharacterIdle::CRY, "browDownRight", 0.22f },
    { CharacterIdle::CRY, "eyeSquintLeft", 0.55f }, { CharacterIdle::CRY, "eyeSquintRight", 0.60f }, { CharacterIdle::CRY, "cheekSquintLeft", 0.40f },
    { CharacterIdle::CRY, "cheekSquintRight", 0.40f }, { CharacterIdle::CRY, "mouthFrownLeft", 0.70f }, { CharacterIdle::CRY, "mouthFrownRight", 0.74f },
    { CharacterIdle::CRY, "mouthStretch", 0.25f }, { CharacterIdle::CRY, "mouthLowerDown", 0.12f }, { CharacterIdle::CRY, "mouthShrugLower", 0.40f },
    { CharacterIdle::CRY, "noseSneerLeft", 0.15f }, { CharacterIdle::CRY, "noseSneerRight", 0.15f }, { CharacterIdle::CRY, "jawOpen", 0.06f },
    { CharacterIdle::SURPRISE, "browInnerUp", 0.75f }, { CharacterIdle::SURPRISE, "browOuterUpLeft", 0.75f }, { CharacterIdle::SURPRISE, "browOuterUpRight", 0.75f },
    { CharacterIdle::SURPRISE, "eyeWideLeft", 0.60f }, { CharacterIdle::SURPRISE, "eyeWideRight", 0.60f }, { CharacterIdle::SURPRISE, "jawOpen", 0.27f },
    { CharacterIdle::SURPRISE, "mouthFunnel", 0.20f },
    { CharacterIdle::ANGER, "browDownLeft", 0.90f }, { CharacterIdle::ANGER, "browDownRight", 0.92f }, { CharacterIdle::ANGER, "eyeSquintLeft", 0.40f },
    { CharacterIdle::ANGER, "eyeSquintRight", 0.40f }, { CharacterIdle::ANGER, "noseSneerLeft", 0.40f }, { CharacterIdle::ANGER, "noseSneerRight", 0.42f },
    { CharacterIdle::ANGER, "mouthPressLeft", 0.50f }, { CharacterIdle::ANGER, "mouthPressRight", 0.50f }, { CharacterIdle::ANGER, "mouthFrownLeft", 0.25f },
    { CharacterIdle::ANGER, "mouthFrownRight", 0.25f }, { CharacterIdle::ANGER, "jawForward", 0.15f },
    { CharacterIdle::RAGE, "browDownLeft", 1.00f }, { CharacterIdle::RAGE, "browDownRight", 0.90f }, { CharacterIdle::RAGE, "eyeSquintLeft", 0.45f },
    { CharacterIdle::RAGE, "eyeWideRight", 0.35f }, { CharacterIdle::RAGE, "noseSneerLeft", 0.60f }, { CharacterIdle::RAGE, "noseSneerRight", 0.40f },
    { CharacterIdle::RAGE, "mouthPressLeft", 0.60f }, { CharacterIdle::RAGE, "mouthPressRight", 0.60f }, { CharacterIdle::RAGE, "mouthFrownLeft", 0.25f },
    { CharacterIdle::RAGE, "mouthFrownRight", 0.25f }, { CharacterIdle::RAGE, "jawForward", 0.25f },
    { CharacterIdle::EYE_ROLL, "browDownLeft", 0.90f }, { CharacterIdle::EYE_ROLL, "browDownRight", 0.75f }, { CharacterIdle::EYE_ROLL, "noseSneerLeft", 0.80f },
    { CharacterIdle::EYE_ROLL, "noseSneerRight", 0.55f }, { CharacterIdle::EYE_ROLL, "mouthUpperUpLeft", 0.40f }, { CharacterIdle::EYE_ROLL, "mouthUpperUpRight", 0.20f },
    { CharacterIdle::EYE_ROLL, "mouthFrownLeft", 0.35f }, { CharacterIdle::EYE_ROLL, "mouthFrownRight", 0.35f }, { CharacterIdle::EYE_ROLL, "eyeSquintLeft", 0.35f },
    { CharacterIdle::EYE_ROLL, "eyeSquintRight", 0.25f },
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

struct ExpressionTwitch { CharacterIdle::Expression expression; vec2 eyes; vec2 strength; vec2 gap; float tremor = 0.0f; float jerk = 0.03f; };

static constexpr ExpressionTwitch EXPRESSION_TWITCHES[] = {
    { CharacterIdle::RAGE, vec2(1.0f, 0.0f), vec2(0.25f, 0.65f), vec2(0.5f, 2.0f), 0.006f },
    { CharacterIdle::PLEASURE, vec2(1.0f, 0.0f), vec2(0.20f, 0.45f), vec2(0.4f, 1.5f), 0.0f, 0.0f },
};

struct ExpressionRoll { CharacterIdle::Expression expression; float yaw; float up; float duration; vec2 gap; };

static constexpr ExpressionRoll EXPRESSION_ROLLS[] = {
    { CharacterIdle::EYE_ROLL, 0.40f, 0.32f, 1.1f, vec2(1.2f, 2.8f) },
};

struct ExpressionQuiver { CharacterIdle::Expression expression; const char* shape; float weight; float rate; };

static constexpr ExpressionQuiver EXPRESSION_QUIVERS[] = {
    { CharacterIdle::CRY, "mouthLowerDown", 0.18f, 5.0f },
    { CharacterIdle::CRY, "mouthPucker", 0.08f, 4.5f },
    { CharacterIdle::CRY, "mouthFrownLeft", 0.18f, 4.0f },
    { CharacterIdle::CRY, "mouthFrownRight", 0.18f, 4.0f },
    { CharacterIdle::CRY, "browInnerUp", 0.12f, 2.5f },

    
    { CharacterIdle::PLEASURE, "mouthUpperUp", 0.24f, 6.5f },
    { CharacterIdle::PLEASURE, "mouthLowerDown", 0.10f, 5.5f },
    // { CharacterIdle::PLEASURE, "noseSneerLeft", 0.16f, 5.0f },
    // { CharacterIdle::PLEASURE, "noseSneerRight", 0.10f, 5.0f },
};

struct VisemeShape { CharacterIdle::Viseme viseme; const char* shape; float weight; };

static constexpr VisemeShape VISEME_SHAPES[] = {
    { CharacterIdle::VISEME_P, "mouthPress", 0.50f },
    { CharacterIdle::VISEME_F, "mouthPress", 0.15f }, { CharacterIdle::VISEME_F, "mouthUpperUp", 0.25f }, { CharacterIdle::VISEME_F, "jawOpen", 0.04f },
    { CharacterIdle::VISEME_TH, "jawOpen", 0.10f }, { CharacterIdle::VISEME_TH, "mouthPart", 0.50f }, { CharacterIdle::VISEME_TH, "mouthLowerDown", 0.10f },
    { CharacterIdle::VISEME_D, "jawOpen", 0.09f }, { CharacterIdle::VISEME_D, "mouthPart", 0.40f }, { CharacterIdle::VISEME_D, "mouthStretch", 0.10f },
    { CharacterIdle::VISEME_K, "jawOpen", 0.13f }, { CharacterIdle::VISEME_K, "mouthPart", 0.40f },
    { CharacterIdle::VISEME_CH, "mouthFunnel", 0.55f }, { CharacterIdle::VISEME_CH, "mouthPucker", 0.15f }, { CharacterIdle::VISEME_CH, "jawOpen", 0.05f },
    { CharacterIdle::VISEME_S, "mouthStretch", 0.30f }, { CharacterIdle::VISEME_S, "mouthLowerDown", 0.20f }, { CharacterIdle::VISEME_S, "mouthUpperUp", 0.12f }, { CharacterIdle::VISEME_S, "jawOpen", 0.03f },
    { CharacterIdle::VISEME_R, "mouthPucker", 0.30f }, { CharacterIdle::VISEME_R, "mouthFunnel", 0.20f }, { CharacterIdle::VISEME_R, "jawOpen", 0.08f },
    { CharacterIdle::VISEME_A, "jawOpen", 0.32f }, { CharacterIdle::VISEME_A, "mouthLowerDown", 0.15f }, { CharacterIdle::VISEME_A, "mouthPart", 0.30f },
    { CharacterIdle::VISEME_E, "jawOpen", 0.20f }, { CharacterIdle::VISEME_E, "mouthStretch", 0.30f }, { CharacterIdle::VISEME_E, "mouthUpperUp", 0.10f },
    { CharacterIdle::VISEME_I, "jawOpen", 0.07f }, { CharacterIdle::VISEME_I, "mouthStretch", 0.45f }, { CharacterIdle::VISEME_I, "mouthLowerDown", 0.20f }, { CharacterIdle::VISEME_I, "mouthSmile", 0.12f },
    { CharacterIdle::VISEME_O, "jawOpen", 0.20f }, { CharacterIdle::VISEME_O, "mouthFunnel", 0.60f }, { CharacterIdle::VISEME_O, "mouthPucker", 0.25f },
    { CharacterIdle::VISEME_U, "jawOpen", 0.07f }, { CharacterIdle::VISEME_U, "mouthPucker", 0.60f }, { CharacterIdle::VISEME_U, "mouthFunnel", 0.20f },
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
static_assert(std::size(VISEME_BLENDS) == CharacterIdle::VISEME_COUNT);
static constexpr float LEAD_IN = 0.14f;
static constexpr float LINE_BEAT = 0.5f;

struct SpokenLine { CharacterIdle::Expression expression; const char* text; };

static constexpr SpokenLine SPOKEN_LINES[] = {
    { CharacterIdle::NEUTRAL, "So, what are we doing today?" },
    { CharacterIdle::NEUTRAL, "I think it might rain tomorrow." },
    { CharacterIdle::NEUTRAL, "Give me a minute, I'm almost ready." },
    { CharacterIdle::NEUTRAL, "Did you hear that, or was it only me?" },
    { CharacterIdle::SMILING, "It's so good to see you again." },
    { CharacterIdle::SMILING, "Today is going to be a great day." },
    { CharacterIdle::SMILING, "I made this for you." },
    { CharacterIdle::LAUGH, "Stop it, I can't breathe!" },
    { CharacterIdle::LAUGH, "That was the worst joke I ever heard." },
    { CharacterIdle::LAUGH, "Wait, wait, tell it again!" },
    { CharacterIdle::SAD, "I really thought you would remember." },
    { CharacterIdle::SAD, "It's fine. I'm used to it." },
    { CharacterIdle::SAD, "I just miss how things were." },
    { CharacterIdle::CRY, "Please don't go." },
    { CharacterIdle::CRY, "I tried so hard." },
    { CharacterIdle::CRY, "I don't want to do this anymore." },
    { CharacterIdle::SURPRISE, "Wait, that was today?" },
    { CharacterIdle::SURPRISE, "No way, you actually did it!" },
    { CharacterIdle::SURPRISE, "Where did you come from?" },
    { CharacterIdle::ANGER, "I told you NOT to do that." },
    { CharacterIdle::ANGER, "We had a deal." },
    { CharacterIdle::ANGER, "Don't walk away from me." },
    { CharacterIdle::RAGE, "Who touched my coffee?" },
    { CharacterIdle::RAGE, "I have had enough of this!" },
    { CharacterIdle::RAGE, "Say that again. I dare you." },
    { CharacterIdle::EYE_ROLL, "Oh, please. You call that a plan?" },
    { CharacterIdle::EYE_ROLL, "I expected nothing, and you still let me down." },
    { CharacterIdle::EYE_ROLL, "How very brave of you." },
    { CharacterIdle::EYE_ROLL, "Oh great, this story again." },
    { CharacterIdle::EYE_ROLL, "Sure, because that worked so well last time." },
    { CharacterIdle::EYE_ROLL, "Wow, what a shock." },
    { CharacterIdle::DISGUST, "Ugh, what is that smell?" },
    { CharacterIdle::DISGUST, "You are not going to eat that, are you?" },
    { CharacterIdle::DISGUST, "Get it away from me." },
    { CharacterIdle::THINK, "Hmm, something is missing here..." },
    { CharacterIdle::THINK, "What if we try it the other way?" },
    { CharacterIdle::THINK, "Now where did I put my keys?" },
    { CharacterIdle::FLIRTY, "Well, hello there." },
    { CharacterIdle::FLIRTY, "Maybe we should watch it together." },
    { CharacterIdle::FLIRTY, "You clean up pretty well." },
    { CharacterIdle::PLEASURE, "Harder! Faster! Yes!" },
    { CharacterIdle::PLEASURE, "Mmmmm" },
    { CharacterIdle::PLEASURE, "Uuhhh" },
    { CharacterIdle::PLEASURE, "Yeess" },
};

static CharacterIdle::Viseme _viseme_of(char p_sound)
{
    switch (p_sound) {
        case 'P': return CharacterIdle::VISEME_P;
        case 'F': return CharacterIdle::VISEME_F;
        case 'T': return CharacterIdle::VISEME_TH;
        case 'D': return CharacterIdle::VISEME_D;
        case 'K': return CharacterIdle::VISEME_K;
        case 'C': return CharacterIdle::VISEME_CH;
        case 'S': return CharacterIdle::VISEME_S;
        case 'R': return CharacterIdle::VISEME_R;
        case 'A': return CharacterIdle::VISEME_A;
        case 'E': return CharacterIdle::VISEME_E;
        case 'I': return CharacterIdle::VISEME_I;
        case 'O': return CharacterIdle::VISEME_O;
        case 'U': return CharacterIdle::VISEME_U;
        default: return CharacterIdle::VISEME_REST;
    }
}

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

const std::array<const char*, CharacterIdle::EXPRESSION_COUNT> CharacterIdle::EXPRESSION_NAMES = {
    "Neutral", "Smile", "Laugh", "Sad", "Cry", "Surprise", "Anger", "Rage", "Eye Roll", "Disgust", "Think", "Flirty", "Pleasure",
};

static constexpr float TALK_KEEP_MOOD = 0.7f;
static constexpr float TALK_KEEP_MOUTH = 0.3f;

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
    _bind_mouth(p_shapes);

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
        if (_shape_weight(p_shapes, s.shape, s.weight, _expression_weights[s.expression])) has_expressions = true;
    }
}

void CharacterIdle::_bind_mouth(const std::vector<std::string>& p_shapes)
{
    _quiver_weights.assign(std::size(EXPRESSION_QUIVERS), std::vector<float>(p_shapes.size(), 0.0f));
    for (size_t i = 0; i < _quiver_weights.size(); ++i) _shape_weight(p_shapes, EXPRESSION_QUIVERS[i].shape, EXPRESSION_QUIVERS[i].weight, _quiver_weights[i]);

    has_mouth = false;
    _stop_line();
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

vec2 CharacterIdle::_blend_expressions(float p_dt)
{
    _next_expression -= p_dt;
    const bool line_done = !_talk_line.empty() && _talk_clock >= _talk_speech_end + LINE_BEAT;
    if (!cycle_expressions) {
        _expression = chosen_expression;
        _next_expression = 0.0f;
    } else if (talking && has_mouth ? line_done : _next_expression <= 0.0f) {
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

float CharacterIdle::_twitch_amount(float p_dt)
{
    static constexpr float ATTACK = 70.0f;
    static constexpr float DECAY = 20.0f;
    const auto it = std::find_if(std::begin(EXPRESSION_TWITCHES), std::end(EXPRESSION_TWITCHES), [&](const ExpressionTwitch& e) { return e.expression == _expression; });
    if (it == std::end(EXPRESSION_TWITCHES)) {
        _twitch_pulses = 0;
        _next_twitch = 0.5f;
    } else if ((_next_twitch -= p_dt) <= 0.0f) {
        if (_twitch_pulses <= 0) _twitch_pulses = std::uniform_int_distribution<int>(2, 6)(_random);
        _twitch_target = _range(it->strength.x, it->strength.y);
        _next_twitch = --_twitch_pulses > 0 ? _range(0.05f, 0.13f) : _range(it->gap.x, it->gap.y);
    }
    _twitch = glm::mix(_twitch, _twitch_target, 1.0f - std::exp(-p_dt * ATTACK));
    _twitch_target *= std::exp(-p_dt * DECAY);
    return _twitch;
}

float CharacterIdle::_roll_progress(float p_dt)
{
    const auto it = std::find_if(std::begin(EXPRESSION_ROLLS), std::end(EXPRESSION_ROLLS), [&](const ExpressionRoll& e) { return e.expression == _expression; });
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

void CharacterIdle::_update_laugh(float p_dt)
{
    static constexpr float RISE = 0.4f;
    static constexpr float RATE_START = 4.4f;
    static constexpr float RATE_END = 3.0f;
    static constexpr float BODY_RATE = 12.0f;
    if (_expression != LAUGH) _next_laugh = 0.15f;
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

void CharacterIdle::_next_line()
{
    std::vector<const char*> lines;
    for (const SpokenLine& l : SPOKEN_LINES) if (l.expression == _expression && l.text != _last_line) lines.push_back(l.text);
    if (lines.empty()) lines.push_back(_last_line ? _last_line : SPOKEN_LINES[0].text);
    caption = _last_line = lines[std::uniform_int_distribution<size_t>(0, lines.size() - 1)(_random)];

    const std::vector<SpeechWord> words = speech_words(caption);
    const float tempo = _range(0.92f, 1.12f);
    const float side = _range(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;
    float at = LEAD_IN;
    _talk_line.clear();
    _talk_line.push_back({ .duration = LEAD_IN });
    _talk_speech_end = at;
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

        const float loud = (0.85f + 0.22f * w.stress) * _range(0.94f, 1.06f) * (exclaim ? 1.2f : 1.0f) * (trail ? 1.0f - 0.45f * closing : 1.0f);
        const float slow = tempo * (1.0f + 0.1f * w.stress) * (exclaim ? 0.92f : 1.0f) * (sentence_end ? 1.35f : 1.0f) * (trail ? 1.0f + 0.25f * closing : 1.0f);
        float vowel_volume = 1.0f;
        for (const char c : w.sounds) {
            sound.viseme = _viseme_of(c);
            sound.start = at;
            const bool vowel = sound.viseme >= VISEME_A;
            const bool first = vowel && vowel_volume == 1.0f;
            sound.duration = (vowel ? _range(0.09f, 0.16f) : _range(0.06f, 0.085f)) * slow;
            sound.volume = vowel ? loud * vowel_volume * _range(0.88f, 1.12f) : 1.0f;
            sound.stress = first ? stress : 0.0f;
            if (vowel) vowel_volume = 0.78f;
            at += sound.duration;
            _talk_line.push_back(sound);
        }

        const bool line_end = i + 1 == words.size();
        if (line_end) _talk_speech_end = at;
        if (!sentence_end && !w.pause) continue;
        sound.viseme = VISEME_REST;
        sound.start = at;
        sound.volume = 1.0f;
        sound.stress = 0.0f;
        sound.settle = sentence_end && (w.mood == SentenceMood::STATEMENT || trail);
        if (line_end) sound.duration = _range(1.0f, 1.8f);
        else if (!sentence_end) sound.duration = _range(0.18f, 0.32f);
        else if (trail) sound.duration = _range(0.6f, 0.9f);
        else if (exclaim) sound.duration = _range(0.35f, 0.5f);
        else sound.duration = _range(0.42f, 0.6f);
        at += sound.duration;
        _talk_line.push_back(sound);
    }
    if (words.empty()) at += 1.0f;
    _talk_end = at;
    _talk_clock = 0.0f;
    _talk_next = 0;
}

void CharacterIdle::_stop_line()
{
    _talk_line.clear();
    _talk_wait = 0.4f;
    _talk_brow_target = 0.0f;
    _talk_tilt_target = 0.0f;
    _talk_away_target = 0.0f;
    _talk_settle_target = 0.0f;
    caption = nullptr;
}

void CharacterIdle::_blend_sounds()
{
    std::fill(_mouth_target.begin(), _mouth_target.end(), 0.0f);
    float total = 0.0f;
    float closure = 0.0f;
    float hiss = 0.0f;
    const SpokenSound* closing = nullptr;
    for (const SpokenSound& s : _talk_line) {
        const VisemeBlend& b = VISEME_BLENDS[s.viseme];
        const float hold = s.viseme == VISEME_REST ? std::max(s.duration * 0.5f - 0.05f, 0.0f) : s.duration * b.hold;
        const float spread = s.viseme == VISEME_REST ? 0.06f : s.duration * b.spread;
        const float away = std::max(std::abs(_talk_clock - s.start - s.duration * 0.5f) - hold, 0.0f) / spread;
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

void CharacterIdle::_update_talk(float p_dt)
{
    const bool speak = talking && has_mouth;
    _talk_level = glm::mix(_talk_level, speak ? 1.0f : 0.0f, 1.0f - std::exp(-p_dt * 8.0f));
    if (!speak || _talk_expression != _expression) _stop_line();
    _talk_expression = _expression;

    if (speak && _talk_line.empty() && (_talk_wait -= p_dt) <= 0.0f) _next_line();
    else if (!_talk_line.empty() && (_talk_clock += p_dt) >= _talk_end) _next_line();

    if (_talk_line.empty()) {
        std::fill(_mouth_target.begin(), _mouth_target.end(), 0.0f);
        _talk_closure = 0.0f;
    } else {
        for (; _talk_next < _talk_line.size() && _talk_line[_talk_next].start <= _talk_clock; ++_talk_next) {
            const SpokenSound& s = _talk_line[_talk_next];
            _talk_stress_target = std::max(_talk_stress_target, s.stress);
            _talk_brow_target = s.brow;
            _talk_tilt_target = s.tilt;
            _talk_away_target = s.away;
            _talk_settle_target = s.settle ? 1.0f : 0.0f;
            if (s.settle && _blink < 0.0f && _range(0.0f, 1.0f) < 0.7f) _blink = 0.0f;
        }
        _blend_sounds();
    }
    const float blend = 1.0f - std::exp(-p_dt * (_talk_line.empty() ? 14.0f : 55.0f));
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

void CharacterIdle::_apply_quiver()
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

void CharacterIdle::_apply_mouth()
{
    for (size_t i = 0; i < weights.size(); ++i) {
        const float keep = _mouth_keep[i] == TALK_KEEP_MOUTH ? TALK_KEEP_MOUTH * (1.0f - _talk_closure) : _mouth_keep[i];
        weights[i] = glm::clamp(weights[i] * glm::mix(1.0f, keep, _talk_level) + _mouth[i] * _talk_level, 0.0f, MAX_WEIGHT);
    }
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
    _update_laugh(dt);
    _update_talk(dt);
    const float laugh = _expression_levels[LAUGH];
    const float ripple = _laugh_ripple * laugh * (1.0f - 0.6f * _talk_level);
    const float body = _laugh_body * laugh;
    const float drive = _laugh_drive * laugh;
    const float stress = _talk_stress * _talk_level;
    const float brow = _talk_brow * _talk_level;
    const float shrug = 0.030f * body + 0.010f * drive;
    const float breath = std::sin(t * 1.45f);
    _turn(p_skeleton, SPINE_LOWER, _axes(-0.01f * breath - 0.025f * drive + 0.010f * body, 0.0f, 0.008f * noise(0.12f, 3.0f)));
    _turn(p_skeleton, SPINE_UPPER, _axes(-0.008f * breath + 0.01f * noise(0.1f, 9.0f) + 0.018f * body, 0.012f * noise(0.09f, 5.0f), 0.0f));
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

    _next_saccade -= dt;
    if (_next_saccade < 0.0f) {
        _next_saccade = _range(0.35f, 1.9f);
        const bool away = _range(0.0f, 1.0f) < 0.1f;
        _saccade.x = away ? _range(-0.22f, 0.22f) : _range(-0.022f, 0.022f);
        _saccade.y = away ? _range(-0.1f, 0.12f) : _range(-0.014f, 0.014f);
        if (away && _blink < 0.0f && _range(0.0f, 1.0f) < 0.5f) _blink = 0.0f;
    }

    _head = glm::mix(_head, want * 0.72f, 1.0f - std::exp(-dt * 3.2f));
    const vec2 head = _head + vec2(0.035f * noise(0.17f, 1.0f) + 0.012f * noise(0.5f, 7.0f), 0.022f * noise(0.2f, 2.0f) - 0.09f * drive + 0.012f * body + 0.045f * stress + 0.03f * _talk_settle * _talk_level);
    const float twitch = _twitch_amount(dt);
    vec2 spasm(0.0f);
    float tremor = 0.0f;
    float jerk = 0.0f;
    for (const ExpressionTwitch& e : EXPRESSION_TWITCHES) {
        const float level = _expression_levels[e.expression];
        spasm += e.eyes * (twitch * level);
        tremor += e.tremor * level;
        jerk += e.jerk * (e.eyes.x - e.eyes.y) * twitch * level;
    }
    const float tilt = 0.035f * noise(0.13f, 4.0f) + 0.02f + tremor * noise(9.0f, 50.0f) + jerk + 0.07f * _laugh_lean * drive + _talk_tilt * _talk_level;
    const vec2 gaze = glm::clamp(want - head + _saccade + vec2(0.24f * _talk_away, 0.10f * std::abs(_talk_away)) * _talk_level, vec2(-0.55f, -0.35f), vec2(0.55f, 0.4f));
    _eye = glm::mix(_eye, gaze, 1.0f - std::exp(-dt * 45.0f));
    _turn(p_skeleton, NECK_LOWER, _axes(head.y * 0.2f, head.x * 0.2f, tilt * 0.3f));
    _turn(p_skeleton, NECK_MIDDLE, _axes(head.y * 0.2f, head.x * 0.2f, tilt * 0.2f));
    _turn(p_skeleton, NECK_UPPER, _axes(head.y * 0.15f, head.x * 0.15f, 0.0f));
    _turn(p_skeleton, HEAD, _axes(head.y * 0.45f, head.x * 0.45f, tilt * 0.5f));
    float rolled = 0.0f;
    float yaw = 0.0f;
    vec2 roll(0.0f);
    vec2 lid(0.18f * drive);
    for (const ExpressionEyes& e : EXPRESSION_EYES) {
        const float level = _expression_levels[e.expression];
        rolled += level;
        yaw += e.yaw * level;
        roll += e.roll * level;
        lid += e.lid * level;
    }
    const float turn = _roll_progress(dt) * glm::pi<float>();
    for (const ExpressionRoll& e : EXPRESSION_ROLLS) {
        const float level = _expression_levels[e.expression];
        const float lift = std::sin(turn) * level;
        rolled += lift;
        yaw -= e.yaw * std::sin(2.0f * turn) * level;
        roll += vec2(e.up * lift);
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
        const float close = glm::clamp(blink + open * (std::max(follow, 0.0f) + 0.04f + lid[side] + spasm[side]), 0.0f, 1.0f);
        _scale(EYE_WIDE_L, side, open);
        _scale(EYE_SQUINT_L, side, 1.0f - 0.7f * blink);
        _add(BLINK_L, side, close);
        _add(BLINK_FIX_L, side, 4.0f * close * (1.0f - close));
        _add(EYE_WIDE_L, side, std::max(-follow, 0.0f) * open);
        _add(EYE_SQUINT_L, side, SMILE * 0.22f * open * neutral.x);
        _add(EYE_SQUINT_L, side, 0.6f * spasm[side] * open);
        _add(EYE_SQUINT_L, side, 0.22f * drive * open);
        _add(SMILE_L, side, 0.22f * drive);
        _add(CHEEK_SQUINT_L, side, 0.7f * spasm[side]);
        _add(NOSE_SNEER_L, side, 0.4f * spasm[side]);
        _add(SMILE_L, side, (SMILE * (1.0f + 0.25f * noise(0.11f, 20.0f)) + (side == 0 ? 0.05f : 0.0f)) * neutral.y);
        _add(BROW_OUTER_L, side, 0.22f * noise(0.16f, 31.0f) + 0.2f * stress + 0.45f * std::max(brow, 0.0f));
        _add(BROW_INNER_L, side, 0.18f * noise(0.13f, 37.0f) + 0.15f * stress + 0.3f * std::max(brow, 0.0f));
        _add(BROW_DOWN_L, side, 0.45f * std::max(-brow, 0.0f));
    }
    _add(JAW_OPEN, 0, 0.20f * drive + 0.12f * ripple);
    _apply_quiver();
    _apply_mouth();
}

}
