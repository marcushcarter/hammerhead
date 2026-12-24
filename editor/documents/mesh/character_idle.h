#pragma once
#include <core/assets/mesh.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <random>
#include <string>
#include <vector>

namespace hh {

struct CharacterIdle
{
    enum Joint : uint32_t {
        SPINE_LOWER, SPINE_UPPER,
        NECK_LOWER, NECK_MIDDLE, NECK_UPPER, HEAD,
        CLAVICLE_L, CLAVICLE_R, SHOULDER_L, SHOULDER_R, UPPER_ARM_L, UPPER_ARM_R, LOWER_ARM_L, LOWER_ARM_R,
        EYE_L, EYE_R,
        JOINT_COUNT
    };

    enum Shape : uint32_t {
        BLINK_L, BLINK_R, BLINK_FIX_L, BLINK_FIX_R, EYE_WIDE_L, EYE_WIDE_R, EYE_SQUINT_L, EYE_SQUINT_R,
        SMILE_L, SMILE_R, BROW_OUTER_L, BROW_OUTER_R, BROW_INNER_L, BROW_INNER_R,
        SHAPE_COUNT
    };

    enum Expression : uint32_t { NEUTRAL, SMILING, LAUGH, SAD, SURPRISE, ANGER, DISGUST, THINK, FLIRTY, PLEASURE, EXPRESSION_COUNT };
    static const std::array<const char*, EXPRESSION_COUNT> EXPRESSION_NAMES;

    static constexpr float EXPRESSION_RATE = 5.5f;
    static constexpr float EXPRESSION_HOLD_MIN = 2.2f;
    static constexpr float EXPRESSION_HOLD_MAX = 4.7f;
    static constexpr float EYE_SPACING = 0.0578f;
    static constexpr float SMILE = 0.28f;
    static constexpr float MAX_WEIGHT = 1.3f;
    static constexpr int32_t NO_SHAPE = -1;
    static constexpr float MAX_STEP = 0.1f;

    std::array<int32_t, JOINT_COUNT> joints{};
    std::array<glm::quat, JOINT_COUNT> parent_rotation{};
    std::array<int32_t, SHAPE_COUNT> shapes{};
    bool ready = false;
    bool has_shapes = false;
    bool has_expressions = false;
    bool cycle_expressions = false;
    Expression chosen_expression = NEUTRAL;
    float scale = 1.0f;
    glm::vec3 rest_eyes = glm::vec3(0.0f);
    std::vector<JointTransform> local;
    std::vector<float> weights;

    glm::quat _arm_l = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::quat _arm_r = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    std::vector<mat4> _global;
    std::mt19937 _random{ 12 };
    double _time = 0.0;
    float _next_blink = 1.6f;
    float _blink = -1.0f;
    float _next_saccade = 0.5f;
    bool _double_blink = false;
    std::array<std::vector<float>, EXPRESSION_COUNT> _expression_weights;
    std::array<float, EXPRESSION_COUNT> _expression_levels{};
    Expression _expression = NEUTRAL;
    float _next_expression = 0.0f;
    glm::vec2 _saccade = glm::vec2(0.0f);
    glm::vec2 _eye = glm::vec2(0.0f);
    glm::vec2 _head = glm::vec2(0.0f);

    float _range(float p_min, float p_max);
    float _blink_amount(float p_dt);
    void _turn(const Skeleton& p_skeleton, Joint p_joint, const glm::quat& p_rotation);
    void _bind_expressions(const std::vector<std::string>& p_shapes);
    glm::vec2 _blend_expressions(float p_dt);
    void _scale(Shape p_left, uint32_t p_side, float p_factor);
    void _add(Shape p_left, uint32_t p_side, float p_weight);
    bool bind(const Skeleton& p_skeleton, const std::vector<std::string>& p_shapes);
    void update(const Skeleton& p_skeleton, float p_dt, const glm::vec3& p_camera);
};

}
