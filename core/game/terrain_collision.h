#pragma once
#include <core/terrain/terrain_source.h>
#include <core/physics/physics_world.h>
#include <core/scene/scene_settings.h>
#include <atomic>
#include <memory>
#include <unordered_map>
#include <vector>

namespace hh {

struct TerrainCollision
{
    static constexpr float LOAD_RADIUS = 160.0f;
    static constexpr float UNLOAD_RADIUS = 220.0f;
    static constexpr uint32_t MAX_INFLIGHT = 4;
    static constexpr float FRICTION = 0.8f;

    struct Build {
        uint64_t cell = 0;
        PhysicsHeightField field;
        std::atomic<bool> done{ false };
    };

    struct Cell {
        int32_t x = 0;
        int32_t z = 0;
        PhysicsBodyId body;
        bool loading = false;
        float distance = 0.0f;
    };

    Guid guid;
    std::filesystem::path path;
    TerrainSettings settings;
    TerrainSource source;
    float ground = 0.0f;
    float lowest = 0.0f;
    bool active = false;
    std::unordered_map<uint64_t, Cell> cells;
    std::vector<std::shared_ptr<Build>> inflight;
    std::vector<uint64_t> _order;

    bool valid() const { return active; }
    void update(PhysicsWorld& r_physics, Guid p_terrain, const std::filesystem::path& p_path, const TerrainSettings& p_settings, const std::vector<vec3>& p_anchors);
    void clear(PhysicsWorld& r_physics);

    static uint64_t _key(int32_t p_x, int32_t p_z) { return ((uint64_t)(uint32_t)p_z << 32) | (uint32_t)p_x; }
    void _open();
    void _stream(PhysicsWorld& r_physics, const std::vector<vec3>& p_anchors);
};

}
