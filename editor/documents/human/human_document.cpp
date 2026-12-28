#include <editor/documents/human/human_document.h>
#include <core/assets/material.h>
#include <core/rendering/renderer.h>
#include <core/scene/components.h>
#include <editor/documents/human/panels/human_details_panel.h>
#include <editor/documents/mesh/mesh_document.h>
#include <imgui.h>
#include <iterator>
#include <vector>

namespace hh {

struct HumanSlot
{
    Guid guid;
    ShadingModel model;
    vec3 color;
    float roughness;
    float scatter_radius;
    float translucency;
};

static constexpr vec3 SKIN_COLOR = vec3(0.80f, 0.62f, 0.53f);

static const HumanSlot SLOTS[] = {
    { { 0x48554D414E000001ull }, ShadingModel::SKIN, SKIN_COLOR, 0.48f, 8.5f, 1.0f },
    { { 0x48554D414E000002ull }, ShadingModel::SKIN, SKIN_COLOR, 0.48f, 8.5f, 1.0f },
    { { 0x48554D414E000003ull }, ShadingModel::SKIN, vec3(0.70f, 0.36f, 0.35f), 0.30f, 5.0f, 0.0f },
    { { 0x48554D414E000004ull }, ShadingModel::SKIN, vec3(0.88f, 0.84f, 0.76f), 0.25f, 5.0f, 0.0f },
    { { 0x48554D414E000005ull }, ShadingModel::SKIN, SKIN_COLOR, 0.48f, 8.5f, 1.0f },
    { { 0x48554D414E000006ull }, ShadingModel::EYE, vec3(0.90f, 0.87f, 0.85f), 0.5f, 8.5f, 1.0f },
};
static constexpr vec3 IRIS_COLOR = vec3(0.36f, 0.27f, 0.18f);

Error HumanDocument::create(EditorContext& ctx)
{
    using enum Error;
    if (!_resolve_path(ctx)) return FAILED;
    if (asset.load(path) != OK) {
        log_write("Human: failed to load '%s'.", path.string().c_str());
        return FAILED;
    }
    if (asset.base != HumanAsset::BASE) {
        log_write("Human: '%s' needs base human %u, this editor has %u.", path.string().c_str(), asset.base, HumanAsset::BASE);
        return FAILED;
    }
    _refresh_title();
    _create_layout();
    layout.add_panel<HumanDetailsPanel>()->tab = this;
    _create_preview();
    if (MeshInstanceComponent* m = preview.try_get<MeshInstanceComponent>(_preview_entity)) m->is_static = false;
    preview.static_version++;
    preview.add<PoseComponent>(_preview_entity);
    orbit.update();
    return OK;
}

const char* HumanDocument::status() const
{
    if (state == BuiltinMeshes::State::FAILED) return "Couldn't build the default human. See the log.";
    return _shown ? nullptr : "Preparing the default human...";
}

void HumanDocument::_show(EditorContext& ctx)
{
    const std::filesystem::path bin = BuiltinMeshes::human_bin();
    RenderResources& resources = ctx.renderer->resources;
    resources.geometry.load(BuiltinMeshes::HUMAN, bin);
    if (!resources.geometry.get(resources.geometry.find(BuiltinMeshes::HUMAN))) {
        state = BuiltinMeshes::State::FAILED;
        return;
    }

    std::vector<Guid> materials;
    for (const HumanSlot& s : SLOTS) {
        Material m;
        m.guid = s.guid;
        m.shading_model = s.model;
        m.color = s.color;
        m.roughness = s.roughness;
        m.scatter_radius = s.scatter_radius;
        m.translucency = s.translucency;
        m.iris_color = IRIS_COLOR;
        resources.materials.set(m);
        materials.push_back(s.guid);
    }
    resources.mesh_slots.set(_preview_model, BuiltinMeshes::HUMAN, materials);
    if (!mesh_read_stats(bin, mesh_stats)) mesh_stats = {};
    rig_preview.source = bin;
    _shown = true;
}

void HumanDocument::_frame_head(EditorContext& ctx)
{
    vec3 center;
    float radius;
    if (_framed || !idle.ready || !rig_preview.bounds(ctx.renderer->resources.geometry, BuiltinMeshes::HUMAN, center, radius)) return;
    const bool keep_view = orbit.keep_view;
    orbit.frame(center, radius);
    _framed = true;
    if (keep_view) return;
    orbit.camera.fov_y = radians(MeshDocument::HEAD_VIEW_FOV);
    orbit.target = idle.rest_eyes + MeshDocument::HEAD_VIEW_OFFSET * idle.scale;
    orbit.distance = glm::clamp(MeshDocument::HEAD_VIEW_DISTANCE * idle.scale, orbit.min_distance, orbit.max_distance);
    orbit.yaw = 0.0f;
    orbit.pitch = 0.0f;
}

void HumanDocument::_update_idle()
{
    if (!_framed || !idle.ready) return;
    idle.update(rig_preview.skeleton_data(), ImGui::GetIO().DeltaTime, orbit.camera.position);
    rig_preview.pose(idle.local.data());
    rig_preview.pose_morphs(idle.face.weights);
    rig_preview.blush = idle.face.blush;
    rig_preview.wrinkles = idle.face.wrinkles;
    rig_preview.apply(preview, _preview_entity);
}

void HumanDocument::tick(EditorContext& ctx, float)
{
    _update_orbit();
    if (!_shown && state != BuiltinMeshes::State::FAILED && ctx.renderer) {
        state = BuiltinMeshes::request_human();
        if (state == BuiltinMeshes::State::READY) _show(ctx);
    }
    if (_shown) {
        rig_preview.refresh(ctx, BuiltinMeshes::HUMAN);
        if (rig_preview.version != _applied_version) {
            rig_preview.apply(preview, _preview_entity);
            _applied_version = rig_preview.version;
            idle.bind(rig_preview.skeleton_data(), rig_preview.morph_names);
        }
        _frame_head(ctx);
    }
    orbit.update();
    _update_idle();
}

}
