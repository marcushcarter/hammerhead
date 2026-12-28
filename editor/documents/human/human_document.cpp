#include <editor/documents/human/human_document.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <core/scene/components.h>
#include <editor/assets/asset_registry.h>
#include <editor/documents/human/panels/human_details_panel.h>
#include <editor/documents/mesh/mesh_document.h>
#include <imgui.h>

namespace hh {

Error HumanDocument::create(EditorContext& ctx)
{
    using enum Error;
    if (!_resolve_path(ctx)) return FAILED;
    if (asset.load(path) != OK) {
        log_write("Human: failed to load '%s'.", path.string().c_str());
        return FAILED;
    }
    saved = asset;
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

void HumanDocument::destroy(EditorContext& ctx)
{
    if (ctx.renderer && _shown && dirty() && ctx.assets && ctx.assets->find(guid)) HumanLibrary::set_materials(ctx.renderer->resources, saved);
    AssetDocument::destroy(ctx);
}

Error HumanDocument::save(EditorContext& ctx)
{
    using enum Error;
    if (!dirty()) return OK;
    if (asset.save(path) != OK) {
        log_write("Human: failed to save '%s'.", path.string().c_str());
        return FAILED;
    }
    saved = asset;
    if (_shown && ctx.project && HumanLibrary::cook(*ctx.project, asset) == HumanLibrary::Cook::FAILED) {
        log_write("Human: couldn't build '%s'.", path.string().c_str());
        return FAILED;
    }
    return OK;
}

void HumanDocument::apply(EditorContext& ctx)
{
    if (ctx.renderer && _shown) HumanLibrary::set_materials(ctx.renderer->resources, asset);
}

void HumanDocument::draw_bones(DebugDraw& r_draw) const
{
    rig_preview.draw_bones(r_draw);
    face_points.draw(r_draw, rig_preview._skin, rig_preview.morph_weights);
}

const char* HumanDocument::status() const
{
    if (state == HumanLibrary::State::FAILED) return "Couldn't build this human. See the log.";
    return _shown ? nullptr : "Preparing the human...";
}

void HumanDocument::_show(EditorContext& ctx)
{
    const std::filesystem::path bin = ctx.project->content_path(guid);
    ctx.renderer->resources.mesh_slots.set(_preview_model, guid, HumanLibrary::slots(guid));
    if (!mesh_read_stats(bin, mesh_stats)) mesh_stats = {};
    if (!face_points.load(bin)) log_write("Human: no face points for '%s'.", path.string().c_str());
    _shown = true;
    apply(ctx);
}

void HumanDocument::_frame_head(EditorContext& ctx)
{
    vec3 center;
    float radius;
    if (_framed || !idle.ready || !rig_preview.bounds(ctx.renderer->resources.geometry, guid, center, radius)) return;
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
    if (!_shown && ctx.renderer && ctx.project && ctx.humans) {
        state = ctx.humans->state(guid);
        if (state == HumanLibrary::State::READY) _show(ctx);
    }
    if (_shown) {
        rig_preview.refresh(ctx, guid);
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
