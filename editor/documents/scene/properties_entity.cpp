#include <editor/documents/scene/properties_panel.h>
#include <core/assets/asset_store.h>
#include <editor/application/editor_context.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <editor/assets/asset_registry.h>
#include <editor/documents/scene/editor_selection.h>
#include <editor/documents/scene/template_document.h>
#include <editor/assets/import/mesh_cooker.h>
#include <IconsFontAwesome6.h>
#include <filesystem>
#include <editor/viewport/shape_gizmo.h>
#include <core/rendering/renderer.h>
#include <core/scene/template.h>
#include <core/scene/scene.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <editor/documents/scene/inspector_archive.h>
#include <editor/documents/scene/property_section.h>

namespace hh {

static constexpr double MESH_STATUS_POLL_S = 1.0;

static const char* _mesh_collision_status(EditorContext& ctx, const Scene& p_world, Entity p_entity)
{
    const MeshInstanceComponent* model = p_world.try_get<MeshInstanceComponent>(p_entity);
    if (!model || !ctx.store || !ctx.assets) return nullptr;
    const AssetRegistry::Entry* entry = ctx.assets->find(ctx.store->model_mesh_guid(model->mesh));
    if (!entry) return nullptr;
    struct Cached { double time = -1.0e9; const char* status = nullptr; };
    static std::unordered_map<std::string, Cached> cache;
    Cached& c = cache[entry->path.string()];
    const double now = ImGui::GetTime();
    if (now - c.time < MESH_STATUS_POLL_S) return c.status;
    c.time = now;
    MeshCooker::CookSettings settings;
    std::filesystem::path source;
    MeshCooker::load_settings(entry->path, settings, source);
    c.status = CollisionCooker::has_collision(entry->path) ? collision_type_label(settings.collision.type) : nullptr;
    return c.status;
}

static void _set_visible(Scene& world, Entity e, bool p_visible)
{
    std::vector<Entity> subtree;
    world.subtree(e, subtree);
    for (const Entity c : subtree) {
        if (world.has<DisabledTag>(c) == !p_visible) continue;
        if (p_visible) world.deferred_remove<DisabledTag>(c);
        else world.deferred_add<DisabledTag>(c);
    }
}

static uint32_t _component_index(const Scene& p_world, const char* p_key)
{
    for (uint32_t i = 0; i < (uint32_t)p_world.components.size(); i++) {
        if (p_world.components[i].key && std::strcmp(p_world.components[i].key, p_key) == 0) return i;
    }
    return UINT32_MAX;
}

static bool _overridden(uint64_t p_overrides, uint32_t p_index)
{
    return p_index < 64 && ((p_overrides >> p_index) & 1ull);
}

void PropertiesPanel::_draw_entity_header(Scene& world, Entity e)
{
    const UiStyle& ui = ui_style();
    NameComponent* name = world.try_get<NameComponent>(e);
    const EntityIdComponent* id = world.try_get<EntityIdComponent>(e);
    const float h = ImGui::GetFrameHeight();
    const float gap = ui.space.sm;
    const bool shown = !world.has<DisabledTag>(e);
    ImGui::SetNextItemWidth(ImMax(1.0f, ImGui::GetContentRegionAvail().x - h - gap));
    if (name) {
        if (ImGui::InputText("##name", name->name, NameComponent::MAX_LENGTH)) world.touch(e);
    } else {
        char placeholder[] = "Entity";
        ImGui::InputText("##name", placeholder, sizeof(placeholder), ImGuiInputTextFlags_ReadOnly);
    }
    if (id && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Id %s", id->guid.to_string().c_str());
    ImGui::SameLine(0.0f, gap);
    if (ImGui::Button(shown ? ICON_FA_EYE "##shown" : ICON_FA_EYE_SLASH "##shown", ImVec2(h, h))) _set_visible(world, e, !shown);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip(shown ? "Disable" : "Enable");
    ImGui::Dummy(ImVec2(0.0f, ImMax(0.0f, ui.section.gap - ImGui::GetStyle().ItemSpacing.y)));
}

void PropertiesPanel::_draw_transform(Scene& world, Entity e)
{
    if (TransformComponent* xf = world.try_get<TransformComponent>(e)) {
        bool changed = false;
        ui_property("Position");
        changed |= ImGui::DragFloat3("##position", &xf->position.x, 0.1f, 0.0f, 0.0f, "%.3f");

        if (rotation_entity != e || rotation_seen != xf->rotation) {
            rotation_euler = degrees(eulerAngles(xf->rotation));
            rotation_entity = e;
            rotation_seen = xf->rotation;
        }
        ui_property("Rotation");
        if (ImGui::DragFloat3("##rotation", &rotation_euler.x, 0.5f, 0.0f, 0.0f, "%.2f")) {
            xf->rotation = quat(radians(rotation_euler));
            rotation_seen = xf->rotation;
            changed = true;
        }

        ui_property("Scale");
        changed |= ImGui::DragFloat3("##scale", &xf->scale.x, 0.01f, 0.0f, 0.0f, "%.3f");


        if (changed) {
            for (int i = 0; i < 3; i++) {
                if (!std::isfinite(xf->position[i]) || std::abs(xf->position[i]) > 1e6f) xf->position[i] = 0.0f;
                if (!std::isfinite(xf->scale[i])) xf->scale[i] = 1.0f;
            }
            if (!std::isfinite(xf->rotation.x) || !std::isfinite(xf->rotation.y) || !std::isfinite(xf->rotation.z) || !std::isfinite(xf->rotation.w)) xf->rotation = quat(1.0f, 0.0f, 0.0f, 0.0f);
            world.touch(e);
        }
    }
}

void PropertiesPanel::_draw_general(Scene& world, Entity e, Template* p_template, uint64_t p_overrides)
{
    const uint32_t transform_index = _component_index(world, "transform");
    const uint32_t disabled_index = _component_index(world, "disabled");
    const bool disabled_overridden = _overridden(p_overrides, disabled_index);
    bool revert = false;
    bool revert_visible = false;
    if (property_section("General", nullptr, _overridden(p_overrides, transform_index) || disabled_overridden ? &revert : nullptr)) {
        _draw_transform(world, e);
        bool visible = !world.has<DisabledTag>(e);
        ui_property("Visible");
        if (ImGui::Checkbox("##visible", &visible)) _set_visible(world, e, visible);
        if (p_template && disabled_overridden) {
            ImGui::SameLine();
            revert_visible = ImGui::SmallButton(ICON_FA_ROTATE_LEFT "##revert_visible");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Revert to the template's value");
        }
    }
    if (!p_template) return;
    if (revert) template_revert_component(world, e, *p_template, transform_index);
    if (revert || revert_visible) template_revert_component(world, e, *p_template, disabled_index);
}

void PropertiesPanel::_draw_template(EditorContext& ctx, Scene& world, Entity e, Template& r_template, uint64_t overrides, bool& r_revert, bool& r_unpack)
{
    if (!property_section("Template")) return;
    const UiStyle& ui = ui_style();
    const bool part = template_is_part(world, e);
    ui_property("Template");
    ImGui::TextColored(ui_vec4(ui.color.asset_template), "%s", r_template.path.filename().string().c_str());
    ui_property("Kind");
    ImGui::TextUnformatted(part ? "Part of an instance" : "Instance");
    ui_property("Actions");
    if (ImGui::SmallButton("Open")) editor_open_template(ctx, r_template.guid);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Open the template as the document");
    if (part) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Select Instance")) ctx.selection->select(template_root_of(world, e));
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(overrides == 0 && part);
    if (ImGui::SmallButton("Revert")) r_revert = true;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(part ? "Reset this entity to the template" : "Reset the whole instance to the template");
    ImGui::SameLine();
    if (ImGui::SmallButton("Unpack")) r_unpack = true;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Turn the instance into plain entities that no longer follow the template");

    std::vector<std::string> fields;
    bool any = false;
    for (uint32_t i = 0; i < (uint32_t)world.components.size() && i < 64; i++) {
        if (!((overrides >> i) & 1ull)) continue;
        any = true;
        const ComponentInfo& info = world.components[i];
        template_overridden_fields(world, e, r_template, i, fields);
        std::string text;
        if (!fields.empty()) {
            for (size_t f = 0; f < fields.size(); f++) text += (f ? ", " : "") + fields[f];
        } else if (std::strcmp(info.key, "parent") == 0) {
            text = "moved";
        } else {
            text = info.has(world, e) ? "added" : "removed";
        }
        ui_property(info.name);
        ImGui::TextColored(ui_vec4(ui.color.accent), "%s", text.c_str());
    }
    if (!any) {
        ui_property("Overrides");
        ImGui::TextDisabled("None");
    }
}

bool PropertiesPanel::_draw_collision(EditorContext& ctx, Scene& world, Entity e)
{
    const UiStyle& ui = ui_style();
    CollisionComponent* col = world.try_get<CollisionComponent>(e);
    bool changed = false;
    static const char* SOURCES[] = { "Mesh", "Shapes" };
    int source = (int)col->source;
    ui_property("Source");
    if (ImGui::Combo("##source", &source, SOURCES, (int)CollisionSource::COUNT)) {
        col->source = (CollisionSource)source;
        if (col->source == CollisionSource::SHAPES && col->shape_count == 0) col->shape_count = 1;
        changed = true;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Mesh: the collision built in the mesh's tab. Shapes: this entity's own shapes, for triggers and meshless things.");
    if (col->source == CollisionSource::MESH) {
        ui_property("Mesh Collision");
        const char* status = _mesh_collision_status(ctx, world, e);
        if (status) ImGui::TextDisabled("%s", status);
        else ImGui::TextColored(ui_vec4(ui.color.danger), "%s", world.has<MeshInstanceComponent>(e) ? "Mesh has no collision" : "Needs a Mesh component");
    }
    static const char* MOTIONS[] = { "Static", "Kinematic", "Dynamic" };
    int motion = (int)col->motion;
    ui_property("Motion");
    if (ImGui::Combo("##motion", &motion, MOTIONS, 3)) {
        col->motion = (PhysicsMotion)motion;
        changed = true;
    }
    if (col->motion == PhysicsMotion::DYNAMIC) {
        ui_property("Mass");
        changed |= ImGui::DragFloat("##mass", &col->mass, 0.1f, 0.01f, 100000.0f, "%.2f kg");
    }
    ui_property("Friction");
    changed |= ImGui::SliderFloat("##friction", &col->friction, 0.0f, 1.0f, "%.2f");
    ui_property("Bounciness");
    changed |= ImGui::SliderFloat("##bounciness", &col->restitution, 0.0f, 1.0f, "%.2f");
    ui_property("Trigger");
    changed |= ImGui::Checkbox("##trigger", &col->trigger);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Detects overlaps without blocking anything");

    if (col->source == CollisionSource::SHAPES) {
        col->shape_count = std::min(col->shape_count, COLLISION_MAX_SHAPES);
        int32_t shape_sel = ctx.selection ? ctx.selection->shape() : -1;
        if (shape_sel >= (int32_t)col->shape_count) shape_sel = -1;
        uint32_t remove_shape = UINT32_MAX;
        ui_property("Shapes");
        ImGui::BeginDisabled(col->shape_count >= COLLISION_MAX_SHAPES);
        if (ImGui::BeginCombo("##add_shape", ICON_FA_PLUS "  Add Shape", ImGuiComboFlags_NoArrowButton)) {
            for (int t = 0; t < (int)CollisionShapeType::COUNT; t++) {
                if (!ImGui::Selectable(SHAPE_NAMES[t])) continue;
                CollisionShapeEntry added;
                added.type = (CollisionShapeType)t;
                col->shapes[col->shape_count++] = added;
                shape_sel = (int32_t)col->shape_count - 1;
                changed = true;
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        for (uint32_t i = 0; i < col->shape_count; i++) {
            ImGui::PushID((int)i);
            char shape_name[32];
            std::snprintf(shape_name, sizeof(shape_name), "    %s", SHAPE_NAMES[(int)col->shapes[i].type]);
            ui_property(shape_name);
            if (ImGui::Selectable(shape_sel == (int32_t)i ? "Selected##shape" : "Select##shape", shape_sel == (int32_t)i, 0, ImVec2(ImMax(1.0f, ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x), 0.0f))) shape_sel = (int32_t)i;
            ImGui::SameLine();
            if (ImGui::SmallButton(ICON_FA_XMARK "##remove_shape")) remove_shape = i;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Remove this shape");
            ImGui::PopID();
        }
        if (remove_shape != UINT32_MAX) {
            for (uint32_t i = remove_shape; i + 1 < col->shape_count; i++) col->shapes[i] = col->shapes[i + 1];
            col->shapes[col->shape_count - 1] = CollisionShapeEntry{};
            col->shape_count--;
            if (shape_sel == (int32_t)remove_shape) shape_sel = -1;
            else if (shape_sel > (int32_t)remove_shape) shape_sel--;
            changed = true;
        }
        if (shape_sel >= 0) {
            CollisionShapeEntry& s = col->shapes[shape_sel];
            int type = (int)s.type;
            ui_property("Type");
            if (ImGui::Combo("##type", &type, SHAPE_NAMES, (int)CollisionShapeType::COUNT)) {
                s.type = (CollisionShapeType)type;
                changed = true;
            }
            const ShapeFields fields = shape_fields(s.type);
            ui_property("Position");
            changed |= ImGui::DragFloat3("##shape_position", &s.position.x, 0.01f, -1000.0f, 1000.0f, "%.2f");
            if (fields.rotation) {
                ui_property("Rotation");
                changed |= ImGui::DragFloat3("##shape_rotation", &s.rotation.x, 0.5f, -360.0f, 360.0f, "%.1f");
            }
            if (fields.half_extents) {
                ui_property("Half Extents");
                changed |= ImGui::DragFloat3("##half_extents", &s.half_extents.x, 0.01f, 0.001f, 1000.0f, "%.2f");
            }
            if (fields.radius) {
                ui_property(fields.top_radius ? "Bottom Radius" : "Radius");
                changed |= ImGui::DragFloat("##shape_radius", &s.radius, 0.01f, 0.001f, 1000.0f, "%.2f");
            }
            if (fields.top_radius) {
                ui_property("Top Radius");
                changed |= ImGui::DragFloat("##top_radius", &s.top_radius, 0.01f, 0.001f, 1000.0f, "%.2f");
            }
            if (fields.half_height) {
                ui_property("Half Height");
                changed |= ImGui::DragFloat("##half_height", &s.half_height, 0.01f, 0.001f, 1000.0f, "%.2f");
            }
        }
        if (ctx.selection && shape_sel != ctx.selection->shape()) ctx.selection->select_shape(shape_sel);
    }
    return changed;
}

void PropertiesPanel::_draw_component(EditorContext& ctx, Scene& world, Entity e, uint32_t p_index, Template* p_template, bool p_overridden)
{
    const ComponentInfo& info = world.components[p_index];
    bool remove = false;
    bool revert = false;
    if (property_section(info.name, &remove, p_overridden ? &revert : nullptr)) {
        const bool was_static = world._is_static(e);
        bool changed = false;
        if (std::strcmp(info.key, "collision") == 0) {
            changed = _draw_collision(ctx, world, e);
        } else {
            InspectorArchive inspector(ctx);
            info.serialize(world, e, inspector);
            changed = inspector.changed;
        }
        if (changed) {
            if (was_static) world.static_version++;
            world.touch(e);
        }
    }
    if (remove) world.deferred_remove_component(e, p_index);
    if (revert && p_template) template_revert_component(world, e, *p_template, p_index);
}

void PropertiesPanel::_draw_add_component(Scene& world, Entity e)
{
    bool addable = false;
    for (uint32_t i = 0; i < (uint32_t)world.components.size() && !addable; i++) addable = world.components[i].addable && !world.components[i].has(world, e);
    ImGui::BeginDisabled(!addable);
    if (ui_list_add_begin("##add_component", "Add Component")) {
        for (uint32_t i = 0; i < (uint32_t)world.components.size(); i++) {
            const ComponentInfo& info = world.components[i];
            if (!info.addable || info.has(world, e)) continue;
            if (ImGui::Selectable(info.name)) world.deferred_add_component(e, i);
        }
        ui_list_add_end();
    }
    ImGui::EndDisabled();
}

void PropertiesPanel::_draw_entity(EditorContext& ctx, Scene& world, Entity e)
{
    Template* tmpl = template_for(world, e);
    const uint64_t overrides = tmpl ? template_overrides(world, e, *tmpl) : 0;
    _draw_entity_header(world, e);
    _draw_general(world, e, tmpl, overrides);
    bool revert = false;
    bool unpack = false;
    if (tmpl) _draw_template(ctx, world, e, *tmpl, overrides, revert, unpack);
    const uint32_t transform_index = _component_index(world, "transform");
    for (uint32_t i = 0; i < (uint32_t)world.components.size(); i++) {
        const ComponentInfo& info = world.components[i];
        if (i == transform_index || !info.addable || !info.key || !info.has(world, e)) continue;
        _draw_component(ctx, world, e, i, tmpl, _overridden(overrides, i));
    }
    property_section_end();
    _draw_add_component(world, e);
    if (revert) editor_revert_template(ctx, e);
    if (unpack) editor_unpack_template(ctx, e);
}

}
