#include <editor/documents/scene/properties_panel.h>
#include <editor/viewport/viewport_windows.h>
#include <editor/application/editor_settings.h>
#include <editor/application/editor_context.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <editor/assets/asset_drag_payload.h>
#include <editor/assets/asset_registry.h>
#include <editor/assets/asset_field.h>
#include <editor/assets/resource_viewer_panel.h>
#include <editor/documents/material/material_editor.h>
#include <editor/documents/scene/editor_selection.h>
#include <editor/documents/scene/scene_document.h>
#include <editor/documents/scene/template_document.h>
#include <editor/play/editor_play.h>
#include <editor/assets/import/mesh_cooker.h>
#include <editor/assets/import/terrain_cooker.h>
#include <core/project/project.h>
#include <drivers/windows/dialogs_win32.h>
#include <IconsFontAwesome6.h>
#include <filesystem>
#include <editor/viewport/shape_gizmo.h>
#include <core/rendering/renderer.h>
#include <core/scene/template.h>
#include <core/scene/scene.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstring>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

namespace hh {

static bool g_section_open = false;

static void _section_end()
{
    if (!g_section_open) return;
    ui_property_grid_end();
    ui_list_body_end();
    g_section_open = false;
}

static bool _section(const char* p_label, bool* r_remove = nullptr, bool* r_revert = nullptr)
{
    _section_end();
    bool* open = ImGui::GetStateStorage()->GetBoolRef(ImGui::GetID(p_label), std::strcmp(p_label, "Entity Info") == 0);
    if (ui_list_item(p_label, nullptr, p_label, nullptr, *open, r_remove, r_revert)) *open = !*open;
    if (!*open) return false;
    ui_list_body_begin();
    if (!ui_property_grid_begin("##grid", 3)) {
        ui_list_body_end();
        return false;
    }
    g_section_open = true;
    return true;
}

static void _name(const char* p_name)
{
    ui_property(p_name);
}

static bool _check(const char* p_id, bool* r_value)
{
    return ImGui::Checkbox(p_id, r_value);
}

static constexpr double MESH_STATUS_POLL_S = 1.0;

static const char* _mesh_collision_status(EditorContext& ctx, const Scene& p_world, Entity p_entity)
{
    const MeshInstanceComponent* model = p_world.try_get<MeshInstanceComponent>(p_entity);
    if (!model || !ctx.renderer || !ctx.assets) return nullptr;
    const uint32_t mesh_index = ctx.renderer->resources.mesh_slots.mesh_index(model->mesh);
    if (!ctx.renderer->resources.geometry.get(mesh_index)) return nullptr;
    const AssetRegistry::Entry* entry = ctx.assets->find(ctx.renderer->resources.geometry.mesh_guids[mesh_index]);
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

void PropertiesPanel::_draw_asset(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ui.panel.padding);
    const bool shown = ImGui::BeginChild("##asset_properties", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (shown) {
        ResourceViewerPanel& viewer = *ctx.resource_viewer;
        viewer.draw_properties(ctx);
        if (viewer.document) {
            ui_spacing();
            const bool dirty = viewer.dirty();
            if (!dirty) ImGui::BeginDisabled();
            if (ImGui::Button(ICON_FA_FLOPPY_DISK "  Save", ImVec2(-FLT_MIN, 0.0f))) viewer.save(ctx);
            if (!dirty) ImGui::EndDisabled();
        }
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }
    ImGui::EndChild();
}

void PropertiesPanel::_sync_tab(EditorContext& ctx)
{
    const bool inspecting = ctx.resource_viewer && ctx.resource_viewer->inspecting;
    if (inspecting && !_was_inspecting && tab != PropertiesTab::MATERIAL) tab = PropertiesTab::ASSET;
    if (!inspecting && tab == PropertiesTab::ASSET) tab = PropertiesTab::ENTITY;
    _was_inspecting = inspecting;
    if (!ctx.selection || ctx.selection->version == _seen_selection) return;
    _seen_selection = ctx.selection->version;
    if (ctx.selection->scene) tab = PropertiesTab::SCENE;
    else if (!ctx.selection->empty() && tab != PropertiesTab::MATERIAL) tab = PropertiesTab::ENTITY;
}

void PropertiesPanel::_draw_tabs(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    struct Tab { PropertiesTab tab; const char* icon; const char* tip; };
    static constexpr Tab TABS[] = {
        { PropertiesTab::SCENE, ICON_FA_EARTH_AMERICAS, "Scene" },
        { PropertiesTab::ENTITY, ICON_FA_CUBE, "Entity" },
        { PropertiesTab::GAME, ICON_FA_GAMEPAD, "Game Settings" },
        { PropertiesTab::ASSET, ICON_FA_FILE_IMAGE, "Asset" },
        { PropertiesTab::MATERIAL, ICON_FA_PALETTE, "Materials" },
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p_min, p_max, ui.color.header, ui.dock.rounding, ImDrawFlags_RoundCornersBottomLeft);
    const bool has_asset = ctx.resource_viewer && ctx.resource_viewer->document;
    const float size = p_max.x - p_min.x - ui.space.xxs * 2.0f;
    float y = p_min.y + ui.space.xxs;
    for (const Tab& t : TABS) {
        if (t.tab == PropertiesTab::ASSET && !has_asset) continue;
        const ImVec2 a(p_min.x + ui.space.xxs, y);
        const ImVec2 b(a.x + size, a.y + size);
        y = b.y + ui.space.xxs;
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID((int)t.tab);
        if (ImGui::InvisibleButton("##tab", ImVec2(size, size))) {
            tab = t.tab;
            if (ctx.resource_viewer && t.tab != PropertiesTab::MATERIAL) {
                if (t.tab == PropertiesTab::ASSET) ctx.resource_viewer->inspect(ctx);
                else ctx.resource_viewer->inspecting = false;
                _was_inspecting = ctx.resource_viewer->inspecting;
            }
        }
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", t.tip);
        ImGui::PopID();
        const bool on = tab == t.tab;
        if (on) dl->AddRectFilled(a, b, ui.color.selection, ui.radius.md);
        else if (hovered) dl->AddRectFilled(a, b, ui.color.header_hover, ui.radius.md);
        ui_text_centered(dl, a, b, on ? ui.color.text_hi : ui.color.text_dim, t.icon);
    }
}

void PropertiesPanel::_draw_game(EditorContext& ctx)
{
    if (ui_category("Display")) {
        UserSettings& game = editor_game_settings();
        bool vsync = game.vsync != 0;
        if (ImGui::Checkbox("V-Sync", &vsync)) game.vsync = vsync ? 1 : 0;
        if (ctx.settings) {
            EditorSettings& s = *ctx.settings;
            if (ImGui::DragInt("Frame Rate Cap", &s.fps_cap, 1.0f, 0, 1000, s.fps_cap == 0 ? "Unlimited" : "%d", ImGuiSliderFlags_AlwaysClamp)) s.dirty = true;
        }
    }
    ui_category_flush();
}

void PropertiesPanel::_draw_world(EditorContext& ctx, bool p_scene)
{
    const UiStyle& ui = ui_style();
    if (!ctx.template_doc && ctx.scene_document && !ctx.scene_document->has_world()) return;
    if (!ctx.scene || !ctx.selection) return;
    Scene& world = *ctx.scene;


    const Entity selected = ctx.selection->primary();
    if (!p_scene && !world.valid(selected)) {
        ImGui::SetCursorPos(ImVec2(ui.space.lg, ui.space.lg));
        ImGui::TextDisabled("Nothing selected");
        return;
    }
    const float inset = ui_category_inset();
    ui_field_push_style();
    const UiStyle::Palette& pal = ui.pal;
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ui_hex_over(0x00000045, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ui_hex_over(0x0000002a, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ui_hex_over(0x00000060, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_Button, ui_hex_over(0x00000045, pal.SECTION_BACK));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui_hex_over(0x0000002a, pal.SECTION_BACK));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui.space.lg, ImFloor((ui.row - ui.space.sm - ImGui::GetFontSize()) * 0.5f)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui.radius.sm);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(inset, ui.space.md));
    const bool shown = ImGui::BeginChild("##properties_scroll", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    g_section_open = false;
    if (shown) {
        if (p_scene) _draw_scene(ctx, world);
        else _draw_entity(ctx, world, selected);
        _section_end();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(5);
    ui_field_pop_style();
}

void PropertiesPanel::draw_contents(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    _sync_tab(ctx);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float strip = ui.dock.header_height;
    _draw_tabs(ctx, o, ImVec2(o.x + strip, o.y + avail.y));
    ImGui::SetCursorScreenPos(ImVec2(o.x + strip, o.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, ui.space.xxs));
    const bool shown = ImGui::BeginChild("##tab_body", ImVec2(ImMax(1.0f, avail.x - strip), avail.y), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (shown) {
        switch (tab) {
            case PropertiesTab::SCENE: _draw_world(ctx, true); break;
            case PropertiesTab::ENTITY: _draw_world(ctx, false); break;
            case PropertiesTab::GAME: _draw_game(ctx); break;
            case PropertiesTab::ASSET: _draw_asset(ctx); break;
            case PropertiesTab::MATERIAL: if (ctx.material_editor) ctx.material_editor->draw(ctx); break;
        }
    }
    ImGui::EndChild();
}

void PropertiesPanel::_draw_scene(EditorContext& ctx, Scene& world)
{
    EnvironmentSettings& env = world.environment;
    if (_section("Environment")) {
        _name("Time of Day");
        ImGui::DragFloat("##time_of_day", &env.time_of_day, 0.02f, 0.0f, 24.0f, "%.2f h");
        _name("Latitude");
        ImGui::DragFloat("##latitude", &env.latitude, 0.2f, -89.0f, 89.0f, "%.1f deg");
        _name("Sun Heading");
        ImGui::DragFloat("##sun_heading", &env.sun_heading, 0.5f, -180.0f, 180.0f, "%.1f deg");
        _name("Sun Intensity");
        ImGui::DragFloat("##sun_intensity", &env.sun_intensity, 0.05f, 0.0f, 100.0f, "%.2f");
        _name("Haze");
        ImGui::DragFloat("##haze", &env.haze, 0.02f, 0.0f, 20.0f, "%.2f");
        _name("Day Cycle (hours / sec)");
        ImGui::DragFloat("##day_cycle_speed", &env.day_cycle_speed, 0.005f, 0.0f, 10.0f, "%.3f");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How fast time of day advances while the game runs. 0 freezes it.");
        _name("Moon Phase (0 new, 0.5 full)");
        ImGui::DragFloat("##moon_phase", &env.moon_phase, 0.005f, 0.0f, 1.0f, "%.3f");
    }
    if (_section("Wind")) {
        _name("Heading");
        ImGui::DragFloat("##wind_heading", &env.wind_heading, 0.5f, -180.0f, 180.0f, "%.1f deg");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Where the wind blows to. 0 is +Z, 90 is +X.");
        _name("Speed");
        ImGui::DragFloat("##wind_speed", &env.wind_speed, 0.05f, 0.0f, 60.0f, "%.2f m/s");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Average wind speed. Gusts also travel at this speed.");
        _name("Gust Size");
        ImGui::DragFloat("##gust_size", &env.gust_size, 0.1f, WindScroll::MIN_GUST_SIZE, 500.0f, "%.1f m");
        _name("Gust Strength");
        ImGui::DragFloat("##gust_strength", &env.gust_strength, 0.005f, 0.0f, 1.0f, "%.2f");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("0 is steady wind. 1 swings between calm and double speed.");
    }
    if (_section("Exposure")) {
        _name("Compensation");
        ImGui::DragFloat("##exposure_compensation", &env.exposure_compensation, 0.02f, -8.0f, 8.0f, "%.2f EV");
        _name("Adapt Range");
        ImGui::DragFloat("##exposure_adapt_range", &env.exposure_adapt_range, 0.02f, 0.0f, 10.0f, "+/- %.2f EV");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How far the view can push exposure away from the sun/moon/sky lighting level.");
        _name("Night Exposure");
        ImGui::DragFloat("##night_exposure", &env.night_exposure, 0.02f, -6.0f, 4.0f, "%.2f EV");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Brightness of night once the eye has adapted. 0 = as bright as day grey, negative = darker nights.");
        _name("Adapt Speed");
        ImGui::DragFloat("##exposure_speed", &env.exposure_speed, 0.02f, 0.0f, 20.0f, "%.2f");
    }
    if (_section("Materials")) {
        _name("Plain (white, no maps)");
        ImGui::Checkbox("##plain_materials", &world.environment.plain_materials);
    }
    if (_section("Physics")) {
        _name("Gravity");
        ImGui::DragFloat("##gravity", &world.physics.gravity, 0.05f, 0.0f, 100.0f, "%.2f m/s2");
    }
    if (_section("Terrain")) {
        const AssetRegistry::Entry* entry = ctx.assets && world.guid.valid() ? ctx.assets->find(world.guid) : nullptr;
        std::error_code ec;
        const bool has_base = entry && ctx.project && std::filesystem::exists(ctx.project->source_path(world.guid), ec);
        const bool busy = entry && ctx.imports && ctx.imports->importing(entry->path);
        _name("Spacing");
        ImGui::DragFloat("##terrain_spacing", &world.terrain.spacing, 0.01f, 0.01f, 100.0f, "%.2f m");
        _name("Height Min");
        ImGui::DragFloat("##terrain_height_min", &world.terrain.height_min, 1.0f, -10000.0f, world.terrain.height_max, "%.1f m");
        _name("Height Max");
        ImGui::DragFloat("##terrain_height_max", &world.terrain.height_max, 1.0f, world.terrain.height_min, 10000.0f, "%.1f m");
        ImGui::BeginDisabled(has_base);
        _name("Size");
        static constexpr uint32_t SIZES[] = { 257, 513, 1025, 2049, 4097, 8193, 16385 };
        char size_label[32];
        std::snprintf(size_label, sizeof(size_label), "%u x %u", world.terrain.size, world.terrain.size);
        if (ImGui::BeginCombo("##terrain_size", size_label)) {
            for (uint32_t s : SIZES) {
                char label[32];
                std::snprintf(label, sizeof(label), "%u x %u", s, s);
                if (ImGui::Selectable(label, s == world.terrain.size)) world.terrain.size = s;
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(has_base ? "The imported heightmap sets the size." : "Samples per side of the flat terrain. Width is (size - 1) x spacing.");
        _name("Base Height");
        ImGui::DragFloat("##terrain_base_height", &world.terrain.base_height, 1.0f, world.terrain.height_min, world.terrain.height_max, "%.1f m");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(has_base ? "The imported heightmap sets the heights." : "Height of the flat terrain.");
        ImGui::EndDisabled();
        _name("Heightmap");
        ImGui::BeginDisabled(!entry || busy);
        if (ImGui::Button(ICON_FA_FILE_IMPORT "  Import...", ImVec2(-FLT_MIN, 0.0f))) {
            const std::wstring file = drivers::Win32Dialogs::open_file(L"Heightmaps\0*.png;*.tga;*.bmp;*.jpg;*.jpeg\0All Files\0*.*\0");
            if (!file.empty()) TerrainCooker::import_heightmap(ctx, world.guid, entry->path, file, world.terrain);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(entry ? "Replaces the base layer with a grayscale image. Use 16-bit for smooth terrain." : "Save the scene first.");
        _name("Maps");
        ImGui::BeginDisabled(!entry || busy);
        if (ImGui::Button(ICON_FA_ARROWS_ROTATE "  Generate", ImVec2(-FLT_MIN, 0.0f))) TerrainCooker::generate(ctx, world.guid, entry->path, world.terrain);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(!entry ? "Save the scene first." : has_base ? "Rebuilds the runtime terrain from the imported heightmap and the current settings." : "Builds a flat terrain from the size and base height.");
    }
}

void PropertiesPanel::_draw_entity(EditorContext& ctx, Scene& world, Entity selected)
{
    const UiStyle& ui = ui_style();
    const Entity e = selected;

    Template* tmpl = template_for(world, e);
    const uint64_t overrides = tmpl ? template_overrides(world, e, *tmpl) : 0;
    const auto component = [&](const char* p_key) {
        for (uint32_t i = 0; i < (uint32_t)world.components.size(); i++) {
            if (world.components[i].key && std::strcmp(world.components[i].key, p_key) == 0) return i;
        }
        return UINT32_MAX;
    };
    const auto overridden = [&](uint32_t p_index) { return p_index < 64 && (overrides >> p_index) & 1ull; };
    const uint32_t transform_index = component("transform");
    const uint32_t model_index = component("mesh");
    const uint32_t collision_index = component("collision");
    const uint32_t movement_index = component("movement");
    const uint32_t disabled_index = component("disabled");

    bool revert_transform = false;
    bool revert_model = false;
    bool revert_visible = false;
    bool revert_entity = false;
    bool revert_movement = false;
    bool revert_collision = false;
    bool unpack = false;

    const auto set_visible = [&](bool p_visible) {
        std::vector<Entity> subtree;
        world.subtree(e, subtree);
        for (const Entity c : subtree) {
            if (world.has<DisabledTag>(c) == !p_visible) continue;
            if (p_visible) world.deferred_remove<DisabledTag>(c);
            else world.deferred_add<DisabledTag>(c);
        }
    };
    {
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
        if (ImGui::Button(shown ? ICON_FA_EYE "##shown" : ICON_FA_EYE_SLASH "##shown", ImVec2(h, h))) set_visible(!shown);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip(shown ? "Disable" : "Enable");
        ImGui::Dummy(ImVec2(0.0f, ImMax(0.0f, ui.section.gap - ImGui::GetStyle().ItemSpacing.y)));
    }

    const bool general_overridden = overridden(transform_index) || overridden(disabled_index);
    if (_section("General", nullptr, general_overridden ? &revert_transform : nullptr)) {
        if (TransformComponent* xf = world.try_get<TransformComponent>(e)) {
            bool changed = false;
            _name("Position");
            changed |= ImGui::DragFloat3("##position", &xf->position.x, 0.1f, 0.0f, 0.0f, "%.3f");

            if (rotation_entity != e || rotation_seen != xf->rotation) {
                rotation_euler = degrees(eulerAngles(xf->rotation));
                rotation_entity = e;
                rotation_seen = xf->rotation;
            }
            _name("Rotation");
            if (ImGui::DragFloat3("##rotation", &rotation_euler.x, 0.5f, 0.0f, 0.0f, "%.2f")) {
                xf->rotation = quat(radians(rotation_euler));
                rotation_seen = xf->rotation;
                changed = true;
            }

            _name("Scale");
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

        bool visible = !world.has<DisabledTag>(e);
        _name("Visible");
        if (_check("##visible", &visible)) set_visible(visible);
        if (tmpl && overridden(disabled_index)) {
            ImGui::SameLine();
            revert_visible = ImGui::SmallButton(ICON_FA_ROTATE_LEFT "##revert_visible");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Revert to the template's value");
        }
    }

    if (tmpl && _section("Template")) {
        const bool part = template_is_part(world, e);
        _name("Template");
        ImGui::TextColored(ui_vec4(ui.color.asset_template), "%s", tmpl->path.filename().string().c_str());
        _name("Kind");
        ImGui::TextUnformatted(part ? "Part of an instance" : "Instance");
        _name("Actions");
        if (ImGui::SmallButton("Open")) editor_open_template(ctx, tmpl->guid);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Open the template as the document");
        if (part) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Select Instance")) ctx.selection->select(template_root_of(world, e));
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(overrides == 0 && part);
        if (ImGui::SmallButton("Revert")) revert_entity = true;
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(part ? "Reset this entity to the template" : "Reset the whole instance to the template");
        ImGui::SameLine();
        if (ImGui::SmallButton("Unpack")) unpack = true;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Turn the instance into plain entities that no longer follow the template");

        std::vector<std::string> fields;
        bool any = false;
        for (uint32_t i = 0; i < (uint32_t)world.components.size() && i < 64; i++) {
            if (!overridden(i)) continue;
            any = true;
            const ComponentInfo& info = world.components[i];
            template_overridden_fields(world, e, *tmpl, i, fields);
            std::string text;
            if (!fields.empty()) {
                for (size_t f = 0; f < fields.size(); f++) text += (f ? ", " : "") + fields[f];
            } else if (std::strcmp(info.key, "parent") == 0) {
                text = "moved";
            } else {
                text = info.has(world, e) ? "added" : "removed";
            }
            _name(info.name);
            ImGui::TextColored(ui_vec4(ui.color.accent), "%s", text.c_str());
        }
        if (!any) {
            _name("Overrides");
            ImGui::TextDisabled("None");
        }
    }

    if (MeshInstanceComponent* model = world.try_get<MeshInstanceComponent>(e)) {
        bool remove = false;
        if (_section("Mesh Instance", &remove, overridden(model_index) ? &revert_model : nullptr)) {
            _name("Mesh");
            if (asset_field(ctx, "", "###model_field", model->mesh, AssetType::MESH)) world.touch(e);
            _name("Tint");
            if (ImGui::ColorEdit4("##model_tint", &model->tint.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) world.touch(e);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Multiplies the material colour. White leaves it unchanged.");
            _name("Static");
            if (_check("##model_static", &model->is_static)) {
                world.touch(e);
                world.static_version++;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Drawn from the cached static instance set. Only affects mesh drawing.");
            _name("Terrain Mesh");
            if (_check("##model_terrain", &model->terrain_mesh)) world.touch(e);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Marks the instance as terrain (INSTANCE_FLAG_TERRAIN_MESH).");
        }
        if (remove) world.deferred_remove<MeshInstanceComponent>(e);
    }

    if (MovementComponent* move = world.try_get<MovementComponent>(e)) {
        bool remove = false;
        if (_section("Movement", &remove, overridden(movement_index) ? &revert_movement : nullptr)) {
            bool changed = false;
            _name("Player");
            changed |= _check("##move_player", &move->player);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Moves with the input, relative to the camera. Off: moved by scripting later.");
            if (!move->player) {
                _name("Wander");
                changed |= _check("##move_wander", &move->wander);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Walks to random spots within 8 m of where it started, pausing a few seconds at each");
            }
            _name("Strafe");
            changed |= _check("##move_strafe", &move->strafe);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Always faces the look direction instead of the way it moves. First person turns this on by itself.");
            _name("Radius");
            changed |= ImGui::DragFloat("##move_radius", &move->radius, 0.005f, 0.05f, 5.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            _name("Height");
            changed |= ImGui::DragFloat("##move_height", &move->height, 0.01f, move->radius * 2.0f + 0.01f, 10.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            _name("Step Height");
            changed |= ImGui::DragFloat("##move_step", &move->step_up, 0.005f, 0.0f, 2.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            _name("Max Slope");
            changed |= ImGui::DragFloat("##move_slope", &move->max_slope, 0.5f, 0.0f, 89.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
            _name("Walk Speed");
            changed |= ImGui::DragFloat("##move_walk", &move->walk_speed, 0.01f, 0.0f, 50.0f, "%.2f m/s", ImGuiSliderFlags_AlwaysClamp);
            _name("Run Speed");
            changed |= ImGui::DragFloat("##move_run", &move->run_speed, 0.01f, 0.0f, 50.0f, "%.2f m/s", ImGuiSliderFlags_AlwaysClamp);
            _name("Sprint Speed");
            changed |= ImGui::DragFloat("##move_sprint", &move->sprint_speed, 0.01f, 0.0f, 50.0f, "%.2f m/s", ImGuiSliderFlags_AlwaysClamp);
            _name("Crouch Speed");
            changed |= ImGui::DragFloat("##move_crouch_speed", &move->crouch_speed, 0.01f, 0.0f, 50.0f, "%.2f m/s", ImGuiSliderFlags_AlwaysClamp);
            _name("Crouch Height");
            changed |= ImGui::DragFloat("##move_crouch_height", &move->crouch_height, 0.01f, 0.2f, 10.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            _name("Acceleration");
            changed |= ImGui::DragFloat("##move_accel", &move->acceleration, 0.05f, 0.1f, 200.0f, "%.1f m/s2", ImGuiSliderFlags_AlwaysClamp);
            _name("Deceleration");
            changed |= ImGui::DragFloat("##move_decel", &move->deceleration, 0.05f, 0.1f, 200.0f, "%.1f m/s2", ImGuiSliderFlags_AlwaysClamp);
            _name("Brake");
            changed |= ImGui::DragFloat("##move_brake", &move->brake, 0.05f, 0.1f, 200.0f, "%.1f m/s2", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How hard the character stops when the input reverses direction before turning around");
            _name("Redirect Rate");
            changed |= ImGui::DragFloat("##move_redirect", &move->redirect_rate, 1.0f, 1.0f, 3600.0f, "%.0f deg/s", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How fast the direction of travel swings toward the input while moving. Lower feels heavier");
            _name("Responsiveness");
            changed |= ImGui::SliderFloat("##move_responsive", &move->responsiveness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("0 keeps full momentum when changing direction, 1 uses Brake and Redirect Rate for sharp, planted direction changes");
            _name("Jump Height");
            changed |= ImGui::DragFloat("##move_jump", &move->jump_height, 0.01f, 0.0f, 20.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            _name("Air Control");
            changed |= ImGui::SliderFloat("##move_air", &move->air_control, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How much of the ground acceleration is available for steering in the air");
            _name("Mass");
            changed |= ImGui::DragFloat("##move_mass", &move->mass, 0.5f, 1.0f, 2000.0f, "%.0f kg", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How hard it is to push around when characters bump into each other");
            _name("Turn Rate");
            changed |= ImGui::DragFloat("##move_turn", &move->turn_rate, 1.0f, 1.0f, 3600.0f, "%.0f deg/s", ImGuiSliderFlags_AlwaysClamp);
            _name("Speed");
            ImGui::TextDisabled("-");
            if (changed) world.touch(e);
        }
        if (remove) world.deferred_remove<MovementComponent>(e);
    }

    const uint32_t camera_index = component("camera");
    bool revert_camera = false;
    if (CameraComponent* cam = world.try_get<CameraComponent>(e)) {
        bool remove = false;
        if (_section("Camera", &remove, overridden(camera_index) ? &revert_camera : nullptr)) {
            bool changed = false;
            static constexpr const char* TYPES[] = { "Orbit", "First Person" };
            static_assert(std::size(TYPES) == (size_t)CameraType::COUNT);
            _name("Type");
            int type = (int)cam->type;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##cam_type", &type, TYPES, (int)CameraType::COUNT)) {
                cam->type = (CameraType)type;
                changed = true;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("V switches between the two in play");
            if (cam->type == CameraType::ORBIT) {
                _name("Distance");
                changed |= ImGui::DragFloat("##cam_distance", &cam->distance, 0.01f, 0.1f, 100.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
                _name("Shoulder Offset");
                changed |= ImGui::DragFloat("##cam_shoulder", &cam->shoulder, 0.01f, -5.0f, 5.0f, "%.2f m");
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Sideways offset of the camera. Negative puts it over the left shoulder.");
                _name("Pivot Height");
                changed |= ImGui::DragFloat("##cam_pivot", &cam->pivot_height, 0.01f, -10.0f, 10.0f, "%.2f m");
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Where the camera looks, in metres above the entity.");
                _name("Collision Radius");
                changed |= ImGui::DragFloat("##cam_radius", &cam->radius, 0.005f, 0.0f, 2.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Size of the sphere that pulls the camera in front of walls");
                _name("Pitch Min");
                changed |= ImGui::DragFloat("##cam_pitch_min", &cam->pitch_min, 0.5f, -89.0f, cam->pitch_max, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
                _name("Pitch Max");
                changed |= ImGui::DragFloat("##cam_pitch_max", &cam->pitch_max, 0.5f, cam->pitch_min, 89.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
            } else {
                _name("Head Bone");
                ImGui::SetNextItemWidth(-FLT_MIN);
                changed |= ImGui::InputTextWithHint("##cam_head", "Found by name", cam->head_bone, sizeof(cam->head_bone));
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Bone the camera sits on. Empty uses the first bone whose name ends in 'head'.");
                _name("Eye Offset");
                changed |= ImGui::DragFloat3("##cam_eye", &cam->eye_offset.x, 0.005f, -2.0f, 2.0f, "%.2f");
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Offset from the head bone, in the character's space (Y up, Z forward)");
                _name("Pitch Min");
                changed |= ImGui::DragFloat("##cam_fp_min", &cam->fp_pitch_min, 0.5f, -89.0f, cam->fp_pitch_max, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
                _name("Pitch Max");
                changed |= ImGui::DragFloat("##cam_fp_max", &cam->fp_pitch_max, 0.5f, cam->fp_pitch_min, 89.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
                _name("Hide Head");
                changed |= _check("##cam_hide_head", &cam->hide_head);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Shrinks the head bone while looking through it, so the camera doesn't see the inside of the head");
                _name("Third Person Actions");
                changed |= _check("##cam_actions_tp", &cam->actions_third_person);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Pulls the camera out to the orbit view while rolling or mantling");
            }
            if (changed) world.touch(e);
        }
        if (remove) world.deferred_remove<CameraComponent>(e);
    }

    const uint32_t character_index = component("character");
    bool revert_character = false;
    if (CharacterComponent* character = world.try_get<CharacterComponent>(e)) {
        bool remove = false;
        if (_section("Character", &remove, overridden(character_index) ? &revert_character : nullptr)) {
            _name("Locomotion Set");
            if (asset_field(ctx, "", "###loco_set", character->set, AssetType::LOCOMOTION)) world.touch(e);
        }
        if (remove) world.deferred_remove<CharacterComponent>(e);
    }

    const uint32_t look_at_index = component("look_at");
    bool revert_look_at = false;
    if (LookAtComponent* look = world.try_get<LookAtComponent>(e)) {
        bool remove = false;
        if (_section("Look At", &remove, overridden(look_at_index) ? &revert_look_at : nullptr)) {
            bool changed = false;
            _name("Camera Weight");
            changed |= ImGui::SliderFloat("##look_camera_weight", &look->camera_weight, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Player only. An Attention Point has to score more than this to take the head off the camera. 0 looks at any point in range, 1 never looks away.");
            _name("Max Yaw");
            changed |= ImGui::DragFloat("##look_yaw", &look->yaw_max, 0.5f, 0.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How far the head turns sideways. Attention Points further round are ignored.");
            _name("Max Pitch");
            changed |= ImGui::DragFloat("##look_pitch", &look->pitch_max, 0.5f, 0.0f, 89.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
            _name("Spine / Neck / Head");
            changed |= ImGui::DragFloat3("##look_split", &look->split.x, 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How the turn is shared between the bones. Adds up to 1 for a full turn.");
            _name("Speed");
            changed |= ImGui::DragFloat("##look_speed", &look->speed, 0.1f, 0.1f, 50.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How tightly the head follows its target");
            _name("Turn Speed");
            changed |= ImGui::DragFloat("##look_turn_speed", &look->turn_speed, 1.0f, 10.0f, 1000.0f, "%.0f deg/s", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Fastest the head turns. Slows down switches between attention points; following one target is unaffected.");
            if (changed) world.touch(e);
        }
        if (remove) world.deferred_remove<LookAtComponent>(e);
    }

    const uint32_t attention_index = component("attention_point");
    bool revert_attention = false;
    if (AttentionPointComponent* point = world.try_get<AttentionPointComponent>(e)) {
        bool remove = false;
        if (_section("Attention Point", &remove, overridden(attention_index) ? &revert_attention : nullptr)) {
            bool changed = false;
            struct Preset { const char* name; const char* tip; float priority; float radius; bool head; };
            static constexpr Preset PRESETS[] = {
                { "Character", "People and creatures. On the head bone, noticed up close.", 0.5f, 12.0f, true },
                { "Enemy", "Mechs and threats. On the head bone, noticed from far away.", 0.9f, 30.0f, true },
                { "Pickup", "Weapons, scrap parts and other collectables. Only noticed nearby.", 0.35f, 5.0f, false },
                { "Prop", "Small things worth a glance when close by.", 0.15f, 3.0f, false },
                { "Landmark", "Doors, wrecks, vistas. Pulls the look from a long way.", 0.6f, 25.0f, false },
            };
            _name("Preset");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##attention_preset", "Apply...")) {
                for (const Preset& p : PRESETS) {
                    if (ImGui::Selectable(p.name)) {
                        point->priority = p.priority;
                        point->radius = p.radius;
                        point->head = p.head;
                        point->offset = vec3(0.0f);
                        changed = true;
                    }
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s Priority %.2f, radius %.0f m.", p.tip, p.priority, p.radius);
                }
                ImGui::EndCombo();
            }
            _name("Enabled");
            changed |= _check("##attention_enabled", &point->enabled);
            _name("Priority");
            changed |= ImGui::SliderFloat("##attention_priority", &point->priority, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("How strongly it pulls the look. Pebble 0.1, person 0.5, mech or explosion 1.0.");
            _name("Radius");
            changed |= ImGui::DragFloat("##attention_radius", &point->radius, 0.05f, 0.0f, 1000.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Characters further away than this don't notice it");
            _name("Head");
            changed |= _check("##attention_head", &point->head);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Follows the head bone of an animated mesh, so others look at the face, not the feet. Uses the Camera's Head Bone if set.");
            _name("Offset");
            changed |= ImGui::DragFloat3("##attention_offset", &point->offset.x, 0.01f, -100.0f, 100.0f, "%.2f");
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Where on the entity to look, in its own space. Added on top of the head when Head is on.");
            if (changed) world.touch(e);
        }
        if (remove) world.deferred_remove<AttentionPointComponent>(e);
    }

    if (CollisionComponent* col = world.try_get<CollisionComponent>(e)) {
        bool remove = false;
        if (_section("Collision", &remove, overridden(collision_index) ? &revert_collision : nullptr)) {
            bool changed = false;
            static const char* SOURCES[] = { "Mesh", "Shapes" };
            int source = (int)col->source;
            _name("Source");
            if (ImGui::Combo("##source", &source, SOURCES, (int)CollisionSource::COUNT)) {
                col->source = (CollisionSource)source;
                if (col->source == CollisionSource::SHAPES && col->shape_count == 0) col->shape_count = 1;
                changed = true;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Mesh: the collision built in the mesh's tab. Shapes: this entity's own shapes, for triggers and meshless things.");
            if (col->source == CollisionSource::MESH) {
                _name("Mesh Collision");
                const char* status = _mesh_collision_status(ctx, world, e);
                if (status) ImGui::TextDisabled("%s", status);
                else ImGui::TextColored(ui_vec4(ui.color.danger), "%s", world.has<MeshInstanceComponent>(e) ? "Mesh has no collision" : "Needs a Mesh component");
            }
            static const char* MOTIONS[] = { "Static", "Kinematic", "Dynamic" };
            int motion = (int)col->motion;
            _name("Motion");
            if (ImGui::Combo("##motion", &motion, MOTIONS, 3)) {
                col->motion = (PhysicsMotion)motion;
                changed = true;
            }
            if (col->motion == PhysicsMotion::DYNAMIC) {
                _name("Mass");
                changed |= ImGui::DragFloat("##mass", &col->mass, 0.1f, 0.01f, 100000.0f, "%.2f kg");
            }
            _name("Friction");
            changed |= ImGui::SliderFloat("##friction", &col->friction, 0.0f, 1.0f, "%.2f");
            _name("Bounciness");
            changed |= ImGui::SliderFloat("##bounciness", &col->restitution, 0.0f, 1.0f, "%.2f");
            _name("Trigger");
            changed |= _check("##trigger", &col->trigger);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Detects overlaps without blocking anything");

            if (col->source == CollisionSource::SHAPES) {
                col->shape_count = std::min(col->shape_count, COLLISION_MAX_SHAPES);
                int32_t shape_sel = ctx.selection ? ctx.selection->shape() : -1;
                if (shape_sel >= (int32_t)col->shape_count) shape_sel = -1;
                uint32_t remove_shape = UINT32_MAX;
                _name("Shapes");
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
                    _name(shape_name);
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
                    _name("Type");
                    if (ImGui::Combo("##type", &type, SHAPE_NAMES, (int)CollisionShapeType::COUNT)) {
                        s.type = (CollisionShapeType)type;
                        changed = true;
                    }
                    const ShapeFields fields = shape_fields(s.type);
                    _name("Position");
                    changed |= ImGui::DragFloat3("##shape_position", &s.position.x, 0.01f, -1000.0f, 1000.0f, "%.2f");
                    if (fields.rotation) {
                        _name("Rotation");
                        changed |= ImGui::DragFloat3("##shape_rotation", &s.rotation.x, 0.5f, -360.0f, 360.0f, "%.1f");
                    }
                    if (fields.half_extents) {
                        _name("Half Extents");
                        changed |= ImGui::DragFloat3("##half_extents", &s.half_extents.x, 0.01f, 0.001f, 1000.0f, "%.2f");
                    }
                    if (fields.radius) {
                        _name(fields.top_radius ? "Bottom Radius" : "Radius");
                        changed |= ImGui::DragFloat("##shape_radius", &s.radius, 0.01f, 0.001f, 1000.0f, "%.2f");
                    }
                    if (fields.top_radius) {
                        _name("Top Radius");
                        changed |= ImGui::DragFloat("##top_radius", &s.top_radius, 0.01f, 0.001f, 1000.0f, "%.2f");
                    }
                    if (fields.half_height) {
                        _name("Half Height");
                        changed |= ImGui::DragFloat("##half_height", &s.half_height, 0.01f, 0.001f, 1000.0f, "%.2f");
                    }
                }
                if (ctx.selection && shape_sel != ctx.selection->shape()) ctx.selection->select_shape(shape_sel);
            }
            if (changed) world.touch(e);
        }
        if (remove) world.deferred_remove<CollisionComponent>(e);
    }

    _section_end();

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

    if (tmpl && revert_transform) {
        template_revert_component(world, e, *tmpl, transform_index);
        template_revert_component(world, e, *tmpl, disabled_index);
    }
    if (tmpl && revert_visible) template_revert_component(world, e, *tmpl, disabled_index);
    if (tmpl && revert_model) template_revert_component(world, e, *tmpl, model_index);
    if (tmpl && revert_collision) template_revert_component(world, e, *tmpl, collision_index);
    if (tmpl && revert_movement) template_revert_component(world, e, *tmpl, movement_index);
    if (tmpl && revert_camera) template_revert_component(world, e, *tmpl, camera_index);
    if (tmpl && revert_character) template_revert_component(world, e, *tmpl, character_index);
    if (tmpl && revert_look_at) template_revert_component(world, e, *tmpl, look_at_index);
    if (tmpl && revert_attention) template_revert_component(world, e, *tmpl, attention_index);
    if (revert_entity) editor_revert_template(ctx, e);
    if (unpack) editor_unpack_template(ctx, e);
}

}
