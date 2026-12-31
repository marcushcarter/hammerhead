#pragma once
#include <core/assets/guid.h>
#include <core/assets/mesh.h>
#include <core/assets/skeleton.h>
#include <core/physics/physics_types.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>

namespace hh {

using namespace glm;

struct EntityIdComponent { Guid guid; };

struct NameComponent
{
    static constexpr uint32_t MAX_LENGTH = 64;
    char name[MAX_LENGTH] = {};
};

struct TransformComponent
{
    vec3 position = vec3(0.0f);
    quat rotation = quat(1.0f, 0.0f, 0.0f, 0.0f);
    vec3 scale = vec3(1.0f);
};

struct MeshInstanceComponent
{
    Guid mesh;
    vec4 tint = vec4(1.0f);
    bool is_static = false;
    bool terrain_mesh = false;
};

struct HairOffsets
{
    vec3 lo = vec3(0.0f);
    vec3 hi = vec3(0.0f);
    uvec3 dims = uvec3(0);
    float reach = 0.0f;
    float gap_min = 0.0f;
    float gap_step = 0.0f;
    float clearance = 0.0f;
    std::vector<vec4> points;
};

struct PoseComponent
{
    std::vector<mat4> skin;
    std::vector<float> morphs;
    float blush = 0.0f;
    vec3 wrinkles = vec3(0.0f);
    HairOffsets hair;
    std::vector<JointTransform> local;
    Guid skeleton;
    uint64_t skin_revision = 0;
};

enum class CollisionShapeType : uint8_t { BOX, SPHERE, CAPSULE, CYLINDER, TAPERED_CYLINDER, TAPERED_CAPSULE, WEDGE, COUNT };
enum class CollisionSource : uint8_t { MESH, SHAPES, COUNT };

static constexpr uint32_t COLLISION_MAX_SHAPES = 8;

struct CollisionShapeEntry
{
    CollisionShapeType type = CollisionShapeType::BOX;
    vec3 position = vec3(0.0f);
    vec3 rotation = vec3(0.0f);
    vec3 half_extents = vec3(0.5f);
    float radius = 0.5f;
    float half_height = 0.5f;
    float top_radius = 0.25f;
};

struct CollisionComponent
{
    CollisionSource source = CollisionSource::MESH;
    PhysicsMotion motion = PhysicsMotion::STATIC;
    float mass = 10.0f;
    float friction = 0.5f;
    float restitution = 0.0f;
    bool trigger = false;
    uint32_t shape_count = 0;
    CollisionShapeEntry shapes[COLLISION_MAX_SHAPES];
};

struct InitialVelocityComponent
{
    vec3 linear = vec3(0.0f);
    vec3 angular = vec3(0.0f);
};

struct ParentComponent
{
    Guid parent;
};

struct TemplateInstanceComponent
{
    Guid tmpl;
};

struct TemplatePartComponent
{
    Guid instance;
    Guid source;
};

struct DisabledTag {};
struct EditorExpandedTag {};

}
