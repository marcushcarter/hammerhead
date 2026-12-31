#pragma once
#include <core/animation/face_animator.h>
#include <core/assets/mesh.h>
#include <core/assets/skeleton.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <string>
#include <vector>

namespace hh {

struct CharacterIdle
{
    enum Joint : uint32_t {
        SPINE_LOWER, SPINE_UPPER,
        NECK_LOWER, NECK_MIDDLE, NECK_UPPER, HEAD,
        CLAVICLE_L, CLAVICLE_R,
        EYE_L, EYE_R,
        JOINT_COUNT
    };

    static constexpr float EXPRESSION_HOLD_MIN = 2.2f;
    static constexpr float EXPRESSION_HOLD_MAX = 4.7f;
    static constexpr float EYE_SPACING = 0.0578f;
    static constexpr float MAX_STEP = 0.1f;
    static constexpr float TURN_ANGLE = 0.6f;
    static constexpr float TURN_EASE = 0.45f;
    static constexpr float TURN_PERIOD = 4.0f;

    FaceAnimator face;
    std::array<int32_t, JOINT_COUNT> joints{};
    std::array<glm::quat, JOINT_COUNT> parent_rotation{};
    bool ready = false;
    bool cycle_expressions = false;
    bool talking = false;
    bool turn_head = false;
    const char* caption = nullptr;
    FaceAnimator::Expression chosen_expression = FaceAnimator::NEUTRAL;
    float scale = 1.0f;
    glm::vec3 rest_eyes = glm::vec3(0.0f);
    std::vector<JointTransform> local;

    std::vector<JointTransform> _stance;
    std::vector<mat4> _global;
    double _time = 0.0;
    float _next_expression = 0.0f;
    float _line_wait = 0.4f;
    const char* _last_line = nullptr;
    FaceAnimator::Expression _line_expression = FaceAnimator::NEUTRAL;
    glm::vec2 _head = glm::vec2(0.0f);
    float _turn_time = 0.0f;

    float _head_turn(float p_dt);

    void _next_line();
    void _stop_line();
    void _drive_speech(float p_dt);
    void _choose_expression(float p_dt);
    void _build_stance(const Skeleton& p_skeleton);
    void _turn(const Skeleton& p_skeleton, Joint p_joint, const glm::quat& p_rotation);
    bool fit(const Skeleton& p_skeleton);
    bool bind(const Skeleton& p_skeleton, const std::vector<std::string>& p_shapes);
    void update(const Skeleton& p_skeleton, float p_dt, const glm::vec3& p_camera);
};

}
