#pragma once
#include <core/assets/particle_asset.h>
#include <editor/assets/builtin/builtin_shapes.h>
#include <editor/documents/asset_document.h>
#include <editor/documents/particle/particle_test.h>
#include <IconsFontAwesome6.h>
#include <filesystem>

namespace hh {

struct ParticleDocument : AssetDocument
{
    static constexpr DocumentKind KIND = DocumentKind::PARTICLE;
    static constexpr const char* ICON = ICON_FA_LEAF;
    static constexpr double DISK_POLL_S = 1.0;
    static constexpr float MAX_DISTANCE = 20.0f;
    static constexpr float SIM_MAX_DISTANCE = 80.0f;
    static constexpr float GROUND_SIZE = 20.0f;
    static constexpr float GROUND_THICKNESS = 2.0f;
    static constexpr float PROP_GREY = 0.45f;
    static constexpr float ROCK_SIZE = 2.5f;
    static constexpr float ROCK_HEIGHT = 0.7f;
    static constexpr float MAX_UPWIND = 20.0f;
    static constexpr uint32_t BURST = 200;
    static constexpr float HEIGHT_SCALE = 0.75f;

    ParticleAsset asset;
    ParticleAsset saved;
    uint32_t seed = 0;
    int32_t cell = ParticleBatch::RANDOM_CELL;
    ParticleTest test;
    bool playing = true;
    bool show_state = false;
    uint64_t _sim_id = 0;
    float _sim_time = 0.0f;
    float _sim_dt = 0.0f;
    float _spawn_debt = 0.0f;
    uint32_t _burst = 0;
    vec2 _drift = vec2(0.0f);
    struct Prop {
        Entity entity;
        bool shown = false;
    };
    Prop _ground;
    Prop _rock;
    bool _framed = false;
    vec3 _position = vec3(0.0f);
    double _disk_poll = -1.0e9;
    std::filesystem::file_time_type _disk_time{};

    static float radius(const ParticleAsset& p_asset);
    static ParticleBatch single(const ParticleAsset& p_asset, uint32_t p_seed, vec3 p_position, int32_t p_cell = ParticleBatch::RANDOM_CELL);

    const char* _type_name() const override { return "Particle"; }
    void _frame();
    void _refresh_disk(EditorContext& ctx);
    void reframe();
    void reroll();
    void set_simulate(bool p_simulate);
    void restart();
    void drop() { _burst += BURST; }
    void _show_prop(Prop& r_prop, bool p_show, BuiltinMesh p_mesh, vec3 p_position, vec3 p_scale);
    void _show_props();
    void _simulate(float p_dt);
    ParticleSim _take_sim();

    bool dirty() const override { return asset != saved; }
    Error create(EditorContext& ctx) override;
    Error save(EditorContext& ctx) override;
    void draw_particles(RenderView& r_view) override;
    void tick(EditorContext& ctx, float p_dt) override;
};

}
