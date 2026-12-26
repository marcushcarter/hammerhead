#include <editor/documents/particle/particle_document.h>
#include <editor/documents/particle/panels/particle_details_panel.h>
#include <core/scene/components.h>
#include <editor/tools/script_editor/particle_script_compiler.h>
#include <glm/gtc/constants.hpp>
#include <imgui.h>
#include <algorithm>

namespace hh {

float ParticleDocument::radius(const ParticleAsset& p_asset)
{
    return p_asset.size.y * glm::one_over_root_two<float>();
}

ParticleBatch ParticleDocument::single(const ParticleAsset& p_asset, uint32_t p_seed, vec3 p_position, int32_t p_cell)
{
    ParticleBatch batch = ParticleBatch::from(p_asset);
    batch.add(p_asset, p_seed, p_position, glm::angleAxis(glm::half_pi<float>(), vec3(1.0f, 0.0f, 0.0f)), p_cell);
    return batch;
}

Error ParticleDocument::create(EditorContext& ctx)
{
    using enum Error;
    if (!_resolve_path(ctx)) return FAILED;
    if (asset.load(path) != OK) {
        log_write("Particle: failed to load '%s'.", path.string().c_str());
        return FAILED;
    }
    saved = asset;
    std::error_code ec;
    _disk_time = std::filesystem::last_write_time(path, ec);
    _refresh_title();

    _create_layout();
    layout.add_panel<ParticleDetailsPanel>()->tab = this;

    preview.initialize();
    preview.load();
    restart();
    if (ctx.particle_scripts) ctx.particle_scripts->request(ctx, asset);
    orbit.update();
    return OK;
}

Error ParticleDocument::save(EditorContext& ctx)
{
    using enum Error;
    if (!dirty()) return OK;
    asset.sanitize();
    if (cell >= (int32_t)asset.cells.size()) cell = ParticleBatch::RANDOM_CELL;
    if (asset.save(path) != OK) {
        log_write("Particle: failed to save '%s'.", path.string().c_str());
        return FAILED;
    }
    saved = asset;
    std::error_code ec;
    _disk_time = std::filesystem::last_write_time(path, ec);
    _refresh_title();
    if (ctx.particle_scripts) ctx.particle_scripts->request(ctx, asset);
    return OK;
}

void ParticleDocument::draw_particles(RenderView& r_view)
{
    if (test.simulate) r_view.particle_sim = _take_sim();
    else r_view.particles.push_back(single(asset, seed, _position, cell));
}

void ParticleDocument::set_simulate(bool p_simulate)
{
    if (test.simulate == p_simulate) return;
    test.simulate = p_simulate;
    playing = true;
    restart();
    reframe();
}

void ParticleDocument::restart()
{
    static uint64_t next_id = 0;
    _sim_id = ++next_id;
    _sim_time = 0.0f;
    _sim_dt = 0.0f;
    _spawn_debt = 1.0f;
    _burst = 0;
    _drift = vec2(0.0f);
}

void ParticleDocument::_show_prop(Prop& r_prop, bool p_show, BuiltinMesh p_mesh, vec3 p_position, vec3 p_scale)
{
    if (r_prop.shown == p_show) return;
    r_prop.shown = p_show;
    if (!p_show) {
        preview.destroy(r_prop.entity);
        return;
    }
    TransformComponent transform;
    transform.position = p_position;
    transform.scale = p_scale;
    r_prop.entity = preview.create();
    preview.add<TransformComponent>(r_prop.entity, transform);
    preview.add<MeshInstanceComponent>(r_prop.entity, { builtin_mesh(p_mesh), vec4(vec3(PROP_GREY), 1.0f) });
}

void ParticleDocument::_show_props()
{
    const bool ground = test.simulate && test.ground;
    viewport.allow_grid = !ground;
    _show_prop(_ground, ground, BuiltinMesh::CUBE, vec3(0.0f, -GROUND_THICKNESS * 0.5f, 0.0f), vec3(GROUND_SIZE, GROUND_THICKNESS, GROUND_SIZE));
    _show_prop(_rock, test.simulate && test.rock, BuiltinMesh::BOULDER_0, vec3(0.0f, ROCK_HEIGHT, 0.0f), vec3(ROCK_SIZE));
}

void ParticleDocument::_simulate(float p_dt)
{
    EnvironmentSettings& env = preview.environment;
    env.wind_heading = test.wind_heading;
    env.wind_speed = test.wind_speed;
    env.gust_strength = test.gust_strength;
    if (!playing) return;
    const float dt = std::clamp(p_dt, 0.0f, ParticleSim::MAX_DT);
    const vec3 wind = env.wind();
    _sim_dt += dt;
    _sim_time += dt;
    _spawn_debt += dt * test.rate;
    _drift += vec2(wind.x, wind.z) * dt;
    preview.wind_scroll.advance(env, dt);
}

ParticleSim ParticleDocument::_take_sim()
{
    ParticleSim sim = ParticleSim::from(asset);
    if (show_state) sim.batch.flags |= PARTICLE_SHOW_STATE;
    sim.id = _sim_id;
    const uint32_t due = (uint32_t)std::max(_spawn_debt, 0.0f);
    _spawn_debt -= (float)due;
    sim.spawn = due + _burst;
    _burst = 0;
    sim.step(_sim_dt);
    _sim_dt = 0.0f;

    vec3 upwind = -preview.environment.wind() * (test.height * 0.5f);
    const float distance = length(upwind);
    if (distance > MAX_UPWIND) upwind *= MAX_UPWIND / distance;
    sim.params.spawn_center = upwind + vec3(0.0f, test.height, 0.0f);
    sim.params.spawn_radius = test.radius;
    sim.params.gravity = preview.physics.gravity;
    sim.params.ground = 0.0f;
    sim.params.drift = _drift;
    sim.params.time = _sim_time;
    sim.params.lifetime = test.lifetime;
    sim.params.show_state = show_state ? 1u : 0u;
    return sim;
}

void ParticleDocument::_frame()
{
    if (_framed) return;
    if (test.simulate) {
        orbit.frame(vec3(0.0f, test.height * 0.4f, 0.0f), std::max(test.height * 0.7f, 1.0f));
        orbit.max_distance = SIM_MAX_DISTANCE;
        _framed = true;
        return;
    }
    _position = vec3(0.0f, asset.size.y * HEIGHT_SCALE, 0.0f);
    orbit.frame(_position, radius(asset));
    orbit.max_distance = std::max(orbit.max_distance, MAX_DISTANCE);
    _framed = true;
}

void ParticleDocument::reframe()
{
    orbit.keep_view = false;
    orbit.yaw = 0.0f;
    orbit.pitch = OrbitCamera{}.pitch;
    _framed = false;
}

void ParticleDocument::reroll()
{
    seed++;
    cell = ParticleBatch::RANDOM_CELL;
}

void ParticleDocument::_refresh_disk(EditorContext& ctx)
{
    const double now = ImGui::GetTime();
    if (now - _disk_poll < DISK_POLL_S || dirty()) return;
    _disk_poll = now;
    std::error_code ec;
    const std::filesystem::file_time_type t = std::filesystem::last_write_time(path, ec);
    if (ec || t == _disk_time) return;
    ParticleAsset disk;
    if (disk.load(path) != Error::OK) return;
    _disk_time = t;
    asset = saved = disk;
    if (ctx.particle_scripts) ctx.particle_scripts->request(ctx, asset);
    cell = ParticleBatch::RANDOM_CELL;
}

void ParticleDocument::tick(EditorContext& ctx, float p_dt)
{
    viewport.drag.can_pan = test.simulate;
    _update_orbit();
    _show_props();
    if (test.simulate) _simulate(p_dt);
    _refresh_disk(ctx);
    _frame();
    orbit.update();
}

}
