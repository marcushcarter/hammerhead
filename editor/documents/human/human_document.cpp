#include <editor/documents/human/human_document.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <core/scene/components.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/builtin_meshes.h>
#include <editor/documents/human/human_face_points.h>
#include <editor/documents/human/panels/human_details_panel.h>
#include <editor/documents/mesh/mesh_document.h>
#include <imgui.h>

namespace hh {

struct HumanBase
{
    MeshRig rig;
    Skeleton skeleton;
    std::vector<std::string> morphs;
    bool ready = false;

    static const HumanBase& get();
};

const HumanBase& HumanBase::get()
{
    static const HumanBase base = [] {
        HumanBase b;
        const std::filesystem::path bin = BuiltinMeshes::human_preview_bin();
        b.ready = mesh_read_rig(bin, b.rig) && mesh_read_morph_names(bin, b.morphs) && b.skeleton.load_cooked(bin) == Error::OK;
        return b;
    }();
    return base;
}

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
    if (ctx.humans && ctx.humans->save(ctx, asset) == HumanLibrary::Cook::FAILED) {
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
    HumanFacePoints::shared().draw(r_draw, rig_preview._skin, rig_preview.morph_weights);
}

const char* HumanDocument::status() const
{
    if (state == HumanLibrary::State::FAILED) return "Couldn't build this human. See the log.";
    return _shown ? nullptr : "Preparing the human...";
}

bool HumanDocument::load_base(EditorContext& ctx)
{
    if (BuiltinMeshes::request_human() != BuiltinMeshes::State::READY) return false;
    GeometryPool& geometry = ctx.renderer->resources.geometry;
    geometry.load(BuiltinMeshes::HUMAN_PREVIEW, BuiltinMeshes::human_preview_bin());
    return HumanBase::get().ready && HumanShapes::get().valid() && geometry.get(geometry.find(BuiltinMeshes::HUMAN_PREVIEW));
}

void HumanDocument::_show(EditorContext& ctx)
{
    RenderResources& resources = ctx.renderer->resources;
    if (!load_base(ctx)) {
        state = HumanLibrary::State::FAILED;
        return;
    }
    resources.mesh_slots.set(_preview_model, BuiltinMeshes::HUMAN_PREVIEW, HumanLibrary::slots(guid));
    if (!mesh_read_stats(ctx.project->content_path(guid), mesh_stats)) mesh_stats = {};
    _shown = true;
    _fit_body();
    idle.bind(rig_preview.skeleton_data(), rig_preview.morph_names);
    apply(ctx);
}

void HumanDocument::_fit_body()
{
    const HumanBase& base = HumanBase::get();
    const HumanShapes& shapes = HumanShapes::get();
    MeshRig rig = base.rig;
    Skeleton skeleton = base.skeleton;
    shape = shapes.shape(asset);
    shapes.move_rig(shape, rig, skeleton);
    rig_preview.show(BuiltinMeshes::HUMAN_PREVIEW, rig, skeleton, base.morphs);
    const float eyes = idle.rest_eyes.y;
    if (idle.ready && idle.fit(rig_preview.skeleton_data()) && _framed) orbit.target.y *= idle.rest_eyes.y / eyes;
    _posed = asset.phenotype;
    _posed_body = asset.body;
}

void HumanDocument::_frame_head()
{
    if (_framed || !idle.ready) return;
    const float height = asset.phenotype.height * 0.01f;
    const bool keep_view = orbit.keep_view;
    orbit.frame(vec3(0.0f, height * 0.5f, 0.0f), height * 0.5f);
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
    std::vector<float> weights = idle.face.weights;
    HumanShapes::get().morphs(shape, weights);
    rig_preview.pose_morphs(weights);
    rig_preview.blush = idle.face.blush;
    rig_preview.wrinkles = idle.face.wrinkles;
    rig_preview.apply(preview, _preview_entity);
}

void HumanDocument::tick(EditorContext& ctx, float)
{
    _update_orbit();
    if (!_shown && ctx.renderer && ctx.project && ctx.humans) {
        state = ctx.humans->state(guid);
        const BuiltinMeshes::State base = BuiltinMeshes::request_human();
        if (base == BuiltinMeshes::State::FAILED) state = HumanLibrary::State::FAILED;
        if (state == HumanLibrary::State::READY && base == BuiltinMeshes::State::READY) _show(ctx);
    }
    if (_shown) {
        if (asset.phenotype != _posed || asset.body != _posed_body) _fit_body();
        _frame_head();
    }
    orbit.update();
    _update_idle();
}

}
