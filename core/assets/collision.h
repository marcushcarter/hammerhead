#pragma once
#include <core/assets/guid.h>
#include <core/base/error.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace hh {

using namespace glm;

enum class CollisionType : uint8_t { MESH, HULL, BOX, SPHERE, CAPSULE, SHAPES, CYLINDER, TAPERED_CYLINDER, TAPERED_CAPSULE, WEDGE, NONE, COUNT };

bool collision_type_shape(CollisionType p_type);

const char* collision_type_name(CollisionType p_type);
const char* collision_type_label(CollisionType p_type);
CollisionType collision_type_from_name(const std::string& p_name, CollisionType p_fallback);

struct CollisionPayloadHeader
{
    uint32_t type;
    uint32_t vertex_count;
    uint32_t triangle_count;
    uint32_t source_triangle_count;
    vec4 bounds_min;
    vec4 bounds_max;
    vec4 center;
    vec4 rotation;
    vec4 half_extents;
};

static_assert(sizeof(CollisionPayloadHeader) == 96, "CollisionPayloadHeader layout changed");
static_assert(std::is_trivially_copyable_v<CollisionPayloadHeader>, "must be blittable");

struct CollisionShape
{
    uint32_t type = (uint32_t)CollisionType::BOX;
    float radius = 0.5f;
    float half_height = 0.5f;
    float top_radius = 0.25f;
    vec4 center = vec4(0.0f);
    vec4 rotation = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    vec4 half_extents = vec4(0.5f, 0.5f, 0.5f, 0.0f);

    CollisionType kind() const { return (CollisionType)type; }
    quat orientation() const { return quat(rotation.w, rotation.x, rotation.y, rotation.z); }
};

static_assert(sizeof(CollisionShape) == 64, "CollisionShape layout changed");
static_assert(std::is_trivially_copyable_v<CollisionShape>, "must be blittable");

struct CollisionPart
{
    uint32_t type = (uint32_t)CollisionType::MESH;
    uint32_t vertex_first = 0;
    uint32_t vertex_count = 0;
    uint32_t index_first = 0;
    uint32_t index_count = 0;

    CollisionType kind() const { return (CollisionType)type; }
};

static_assert(sizeof(CollisionPart) == 20, "CollisionPart layout changed");
static_assert(std::is_trivially_copyable_v<CollisionPart>, "must be blittable");

struct Collision
{
    Guid guid;
    CollisionType type = CollisionType::MESH;
    std::vector<vec3> vertices;
    std::vector<uint32_t> indices;
    uint32_t source_triangles = 0;
    vec3 bounds_min = vec3(0.0f);
    vec3 bounds_max = vec3(0.0f);
    vec3 center = vec3(0.0f);
    quat rotation = quat(1.0f, 0.0f, 0.0f, 0.0f);
    vec3 half_extents = vec3(0.0f);
    float radius = 0.0f;
    float half_height = 0.0f;
    std::vector<CollisionShape> shapes;
    std::vector<CollisionPart> parts;

    uint32_t triangle_count() const { return (uint32_t)(indices.size() / 3); }
    bool has_triangle_mesh() const;
    bool primitive() const { return type == CollisionType::BOX || type == CollisionType::SPHERE || type == CollisionType::CAPSULE; }

    std::vector<uint8_t> to_payload() const;
    Error from_payload(const uint8_t* p_data, size_t p_size);
};

}
