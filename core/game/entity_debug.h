#pragma once
#include <core/physics/collision_mesh_cache.h>
#include <core/debug/debug_draw.h>
#include <core/scene/scene.h>
#include <vector>

namespace hh {

struct AssetStore;
struct Project;
struct Camera;

enum EntityDebug : uint32_t
{
    ENTITY_DEBUG_COLLISION = 1u << 0,
    ENTITY_DEBUG_BONES = 1u << 1,
};

struct EntityDebugSource
{
    const AssetStore& assets;
    const Project* project = nullptr;
    CollisionMeshCache* meshes = nullptr;
};

void debug_draw_entity(DebugDraw& r_draw, const Scene& p_scene, Entity p_entity, const EntityDebugSource& p_source, uint32_t p_kinds);
void debug_draw_entities(DebugDraw& r_draw, const Scene& p_scene, const std::vector<Entity>& p_entities, const EntityDebugSource& p_source, uint32_t p_kinds);
void debug_draw_nearby(DebugDraw& r_draw, const Scene& p_scene, const EntityDebugSource& p_source, uint32_t p_kinds, const Camera& p_camera);
void debug_draw_scene(DebugDraw& r_draw, const Scene& p_scene, const EntityDebugSource& p_source, uint32_t p_kinds);

}
