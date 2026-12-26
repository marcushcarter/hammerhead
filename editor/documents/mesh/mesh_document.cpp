#include <editor/documents/mesh/mesh_document.h>
#include <core/base/debug_draw.h>
#include <core/assets/asset_common.h>
#include <core/io/file_io.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <core/scene/components.h>
#include <core/scene/scene.h>
#include <editor/documents/mesh/panels/mesh_details_panel.h>
#include <core/rendering/features/editor/outline_feature.h>
#include <editor/viewport/viewport.h>
#include <editor/assets/import/mesh_cooker.h>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>
#include <toml++/toml.hpp>
#include <algorithm>
#include <sstream>

namespace hh {

Error MeshDocument::create(EditorContext& ctx)
{
    using enum Error;
    if (!_resolve_path(ctx)) return FAILED;
    _refresh_title();

    _create_layout();
    layout.add_panel<MeshDetailsPanel>()->tab = this;

    _create_preview();
    if (MeshInstanceComponent* m = preview.try_get<MeshInstanceComponent>(_preview_entity)) m->is_static = false;
    preview.static_version++;
    preview.add<PoseComponent>(_preview_entity);
    Guid asset_guid;
    mesh_asset_materials(path, asset_guid, saved_materials, &slot_names);
    materials = saved_materials;
    _preview_materials = materials;
    ctx.renderer->resources.mesh_slots.set(_preview_model, guid, _preview_materials);

    orbit.update();
    return OK;
}

Error MeshDocument::save(EditorContext& ctx)
{
    using enum Error;
    if (!dirty() || !ctx.project) return OK;
    if (materials_dirty()) {
        if (!mesh_save_asset_materials(path, materials)) {
            log_write("Mesh: failed to save the materials of '%s'.", path.string().c_str());
            return FAILED;
        }
        saved_materials = materials;
        if (ctx.renderer) ctx.renderer->resources.mesh_slots.set(guid, guid, materials);
    }
    _refresh_title();
    return OK;
}

void MeshDocument::tick(EditorContext& ctx, float)
{
    _update_orbit();
    _refresh_stats(ctx);
    if (ImGui::GetTime() - _materials_poll >= STATS_POLL_S) {
        _materials_poll = ImGui::GetTime();
        _refresh_materials(ctx);
    }
    if (ctx.renderer && materials != _preview_materials) {
        _preview_materials = materials;
        ctx.renderer->resources.mesh_slots.set(_preview_model, guid, _preview_materials);
    }
    rig_preview.refresh(ctx, guid);
    if (rig_preview.version != _applied_version) {
        rig_preview.apply(preview, _preview_entity);
        _applied_version = rig_preview.version;
        idle.bind(rig_preview.skeleton_data(), rig_preview.morph_names);
        if (detect_character && idle.ready) {
            detect_character = false;
            character = idle.face.has_shapes && idle.face.has_expressions;
        }
    }
    const bool keep_view = orbit.keep_view;
    if (!_character_shown || !idle.ready) _frame(ctx);
    if (_framed && keep_view && character && idle.ready) _character_shown = true;
    orbit.update();
    _update_character();
    _update_hair(ctx);
}

void MeshDocument::hover_slot(uint32_t p_slot)
{
    _hovered_slot = p_slot;
    _hovered_slot_frame = ImGui::GetFrameCount();
}

uint32_t MeshDocument::highlighted_slot() const
{
    return ImGui::GetFrameCount() - _hovered_slot_frame <= 1 ? _hovered_slot : OutlineFeature::ALL_SLOTS;
}

void MeshDocument::_update_character()
{
    if (!_framed && !_character_shown) return;
    const bool show = character && idle.ready;
    if (show && !_character_shown) {
        _static_orbit = orbit;
        orbit.camera.fov_y = radians(HEAD_VIEW_FOV);
        _frame_head();
    }
    if (!show && _character_shown) {
        if (_static_orbit) {
            orbit = *_static_orbit;
        } else {
            orbit.camera.fov_y = Camera{}.fov_y;
            _framed = false;
        }
        _static_orbit.reset();
        orbit.update();
        if (rig_preview.skeleton_data().joint_count()) rig_preview.pose(rig_preview.skeleton_data().rest.data());
        rig_preview.pose_morphs({});
        rig_preview.blush = 0.0f;
        rig_preview.wrinkles = vec3(0.0f);
        rig_preview.apply(preview, _preview_entity);
    }
    _character_shown = show;
    if (!show) return;
    idle.update(rig_preview.skeleton_data(), ImGui::GetIO().DeltaTime, orbit.camera.position);
    rig_preview.pose(idle.local.data());
    rig_preview.pose_morphs(idle.face.weights);
    rig_preview.blush = idle.face.blush;
    rig_preview.wrinkles = idle.face.wrinkles;
    rig_preview.apply(preview, _preview_entity);
}

HairSim::Bones MeshDocument::_hair_bones() const
{
    const Skeleton& skeleton = rig_preview.skeleton_data();
    const std::vector<std::string>& joints = rig_preview.rig.joints;
    const auto mesh_joint = [&](int32_t p_joint) {
        if (p_joint == SKELETON_NO_JOINT) return -1;
        const auto found = std::find(joints.begin(), joints.end(), skeleton.names[p_joint]);
        return found == joints.end() ? -1 : (int32_t)(found - joints.begin());
    };
    HairSim::Bones bones;
    const int32_t head = skeleton.find("head");
    if (head == SKELETON_NO_JOINT) return bones;
    int32_t neck = head;
    int32_t torso = skeleton.parents[head];
    while (torso != SKELETON_NO_JOINT && skeleton.names[torso].find("neck") != std::string::npos) {
        neck = torso;
        torso = skeleton.parents[torso];
    }
    std::vector<mat4> global(skeleton.joint_count());
    skeleton.globals(skeleton.rest.data(), global.data());
    bones.head = mesh_joint(head);
    bones.torso = neck == head ? -1 : mesh_joint(torso);
    bones.head_height = global[head][3].y;
    bones.neck_height = global[neck][3].y;
    return bones;
}

void MeshDocument::_update_hair(EditorContext& ctx)
{
    PoseComponent* pose = preview.try_get<PoseComponent>(_preview_entity);
    if (!pose || !ctx.project) return;
    const bool wanted = _character_shown && hair_physics && mesh_stats.hair_triangles;
    if (wanted && _hair_version != rig_preview.version) {
        _hair_version = rig_preview.version;
        MeshHairGrid grid;
        mesh_read_hair_grid(ctx.project->content_path(guid), grid);
        if (hair.load(grid, _hair_bones(), idle.rest_eyes, idle.scale) != Error::OK) log_write("Mesh: '%s' has no hair physics data, reimport it.", path.string().c_str());
    }
    if (!wanted || !hair.ready) {
        hair.reset();
        if (pose->hair.points.empty()) return;
        pose->hair = {};
        pose->skin_revision++;
        return;
    }
    hair.step(rig_preview._skin, ImGui::GetIO().DeltaTime, hair_swing);
    pose->hair = hair.offsets;
    pose->skin_revision++;
}

void MeshDocument::_frame_head()
{
    orbit.target = idle.rest_eyes + HEAD_VIEW_OFFSET * idle.scale;
    orbit.distance = glm::clamp(HEAD_VIEW_DISTANCE * idle.scale, orbit.min_distance, orbit.max_distance);
    orbit.yaw = 0.0f;
    orbit.pitch = 0.0f;
    orbit.update();
}

void MeshDocument::reframe()
{
    if (_character_shown) {
        _frame_head();
        return;
    }
    orbit.keep_view = false;
    orbit.yaw = 0.0f;
    orbit.pitch = OrbitCamera{}.pitch;
    _framed = false;
}

void MeshDocument::_frame(EditorContext& ctx)
{
    if ((_framed && _framed_version == rig_preview.version) || !ctx.renderer) return;
    vec3 center;
    float radius;
    if (!rig_preview.bounds(ctx.renderer->resources.geometry, guid, center, radius)) return;
    orbit.frame(center, radius);
    _framed = true;
    _framed_version = rig_preview.version;
}

void MeshDocument::_refresh_stats(EditorContext& ctx)
{
    const double now = ImGui::GetTime();
    if (now - _stats_poll < STATS_POLL_S || !ctx.project) return;
    _stats_poll = now;

    const std::filesystem::path bin = ctx.project->content_path(guid);
    std::error_code ec;
    const std::filesystem::file_time_type t = std::filesystem::last_write_time(bin, ec);
    if (ec || t == _stats_time) return;
    _stats_time = t;
    _framed = false;
    if (!mesh_read_stats(bin, mesh_stats)) mesh_stats = {};
}

void MeshDocument::_refresh_materials(EditorContext& ctx)
{
    (void)ctx;
    if (path.empty()) return;
    Guid asset_guid;
    std::vector<Guid> disk;
    std::vector<std::string> names;
    if (!mesh_asset_materials(path, asset_guid, disk, &names)) return;
    slot_names = std::move(names);
    if (disk == saved_materials) return;
    if (!materials_dirty()) materials = disk;
    saved_materials = disk;
}


}
