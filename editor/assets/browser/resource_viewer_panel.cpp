#include <editor/assets/browser/resource_viewer_panel.h>
#include <core/assets/asset_common.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/documents/animation/animation_document.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <editor/assets/browser/asset_field.h>
#include <editor/assets/asset_registry.h>
#include <editor/documents/document_manager.h>
#include <editor/documents/human/human_document.h>
#include <editor/documents/mesh/mesh_document.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/documents/scene/editor_selection.h>
#include <editor/ui/ui_widgets.h>
#include <core/base/strings.h>
#include <editor/ui/toolbar_row.h>
#include <editor/viewport/tool_strip.h>
#include <core/debug/debug_draw.h>
#include <core/rendering/render_path/editor_render_path.h>
#include <core/settings/settings_apply.h>
#include <editor/ui/ui_style.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hh {

ResourceViewerPanel::ResourceViewerPanel() = default;
ResourceViewerPanel::~ResourceViewerPanel() = default;

bool ResourceViewerPanel::_close_current(EditorContext& ctx)
{
    if (document) {
        if (document->dirty() && !DocumentManager::_confirm_discard(ctx, *document)) return false;
        document->destroy(ctx);
        document.reset();
        scrubbing = false;
    }
    kind = ViewerKind::NONE;
    guid = {};
    path.clear();
    _title.clear();
    return true;
}

bool ResourceViewerPanel::close(EditorContext& ctx)
{
    const Guid closing = guid;
    if (!_close_current(ctx)) return false;
    const int tab = _find_tab(closing);
    if (tab >= 0) tabs.erase(tabs.begin() + tab);
    return true;
}

int ResourceViewerPanel::_find_tab(Guid p_guid) const
{
    for (size_t i = 0; i < tabs.size(); i++) if (tabs[i].guid == p_guid) return (int)i;
    return -1;
}

void ResourceViewerPanel::_park(EditorContext& ctx)
{
    if (kind == ViewerKind::NONE) return;
    const int tab = _find_tab(guid);
    if (document) {
        if (tab >= 0 && document->dirty()) {
            tabs[tab].document = std::move(document);
        } else {
            document->destroy(ctx);
            document.reset();
        }
    }
    scrubbing = false;
    kind = ViewerKind::NONE;
    guid = {};
    path.clear();
    _title.clear();
}

bool ResourceViewerPanel::activate(EditorContext& ctx, size_t p_index)
{
    if (p_index >= tabs.size()) return false;
    const Tab& t = tabs[p_index];
    const Guid g = t.guid;
    const std::filesystem::path p = t.path;
    return open_document(ctx, t.kind, g, p);
}

bool ResourceViewerPanel::close_tab(EditorContext& ctx, size_t p_index)
{
    if (p_index >= tabs.size()) return false;
    if (tabs[p_index].guid == guid && kind != ViewerKind::NONE) return close(ctx);
    if (AssetDocument* d = tabs[p_index].document.get()) {
        if (d->dirty() && !DocumentManager::_confirm_discard(ctx, *d)) return false;
        d->destroy(ctx);
    }
    tabs.erase(tabs.begin() + p_index);
    return true;
}

bool ResourceViewerPanel::tab_dirty(size_t p_index) const
{
    if (p_index >= tabs.size()) return false;
    if (tabs[p_index].guid == guid && kind != ViewerKind::NONE) return dirty();
    return tabs[p_index].document && tabs[p_index].document->dirty();
}

bool ResourceViewerPanel::any_dirty() const
{
    for (size_t i = 0; i < tabs.size(); i++) if (tab_dirty(i)) return true;
    return dirty();
}

void ResourceViewerPanel::save_all(EditorContext& ctx)
{
    if (dirty()) save(ctx);
    for (Tab& t : tabs) if (t.document && t.document->dirty()) t.document->save(ctx);
}

bool ResourceViewerPanel::confirm_discard_all(EditorContext& ctx)
{
    if (dirty() && !DocumentManager::_confirm_discard(ctx, *document)) return false;
    for (Tab& t : tabs) {
        if (t.document && t.document->dirty() && !DocumentManager::_confirm_discard(ctx, *t.document)) return false;
    }
    return true;
}

static void _keep_face(ResourceViewerPanel::Tab& r_tab, const CharacterIdle& p_idle)
{
    r_tab.cycle_expressions = p_idle.cycle_expressions;
    r_tab.chosen_expression = p_idle.chosen_expression;
    r_tab.talking = p_idle.talking;
    r_tab.chosen_breathing = p_idle.face.chosen_breathing;
}

static void _restore_face(const ResourceViewerPanel::Tab& p_tab, CharacterIdle& r_idle)
{
    r_idle.cycle_expressions = p_tab.cycle_expressions;
    r_idle.chosen_expression = (FaceAnimator::Expression)p_tab.chosen_expression;
    r_idle.talking = p_tab.talking;
    r_idle.face.chosen_breathing = p_tab.chosen_breathing;
}

template <class T>
static std::unique_ptr<AssetDocument> _make_document()
{
    auto doc = std::make_unique<T>();
    doc->kind = T::KIND;
    return doc;
}

bool ResourceViewerPanel::open_document(EditorContext& ctx, ViewerKind p_kind, Guid p_guid, const std::filesystem::path& p_path)
{
    if (kind == p_kind && guid == p_guid) return true;
    _park(ctx);
    const int tab = _find_tab(p_guid);
    if (tab >= 0 && tabs[tab].document) {
        document = std::move(tabs[tab].document);
        kind = p_kind;
        guid = p_guid;
        path = p_path;
        _title = p_path.filename().string();
        ctx.renderer->main_view._last_scene = nullptr;
        return true;
    }
    std::unique_ptr<AssetDocument> doc;
    switch (p_kind) {
        case ViewerKind::ANIMATION: doc = _make_document<AnimationDocument>(); break;
        case ViewerKind::MESH: doc = _make_document<MeshDocument>(); break;
        case ViewerKind::PARTICLE: doc = _make_document<ParticleDocument>(); break;
        case ViewerKind::HUMAN: doc = _make_document<HumanDocument>(); break;
        default: return false;
    }
    doc->guid = p_guid;
    doc->path = p_path;
    if (doc->create(ctx) != Error::OK) return false;
    doc->_created = true;
    doc->orbit.yaw = 0.0f;
    doc->orbit.update();
    doc->viewport.camera = &doc->orbit.camera;
    doc->viewport.drag.left_rotate = false;
    doc->viewport.drag.keys = false;
    doc->viewport.drag.can_pan = p_kind == ViewerKind::MESH || p_kind == ViewerKind::HUMAN;
    doc->viewport.drag.can_zoom = p_kind == ViewerKind::MESH || p_kind == ViewerKind::PARTICLE || p_kind == ViewerKind::HUMAN;
    document = std::move(doc);
    const bool first_open = tab < 0 || tabs[tab].restored;
    if (tab < 0) tabs.push_back({ p_kind, p_guid, p_path, nullptr });
    else tabs[tab].restored = false;
    if (first_open) {
        if (p_kind == ViewerKind::MESH) static_cast<MeshDocument&>(*document).detect_character = true;
    } else if (p_kind == ViewerKind::MESH) {
        MeshDocument& m = static_cast<MeshDocument&>(*document);
        m.character = tabs[tab].character;
        _restore_face(tabs[tab], m.idle);
    } else if (p_kind == ViewerKind::HUMAN) {
        _restore_face(tabs[tab], static_cast<HumanDocument&>(*document).idle);
    } else if (p_kind == ViewerKind::PARTICLE) {
        static_cast<ParticleDocument&>(*document).test = tabs[tab].particle;
    }
    kind = p_kind;
    guid = p_guid;
    path = p_path;
    _title = p_path.filename().string();
    ctx.renderer->main_view._last_scene = nullptr;
    return true;
}

void ResourceViewerPanel::release(EditorContext& ctx)
{
    if (document) {
        document->destroy(ctx);
        document.reset();
    }
    for (Tab& t : tabs) if (t.document) t.document->destroy(ctx);
    tabs.clear();
    kind = ViewerKind::NONE;
    guid = {};
    path.clear();
    _title.clear();
}

void ResourceViewerPanel::sync_files(EditorContext& ctx)
{
    if (!ctx.assets || ctx.assets->dirty) return;
    for (size_t i = 0; i < tabs.size();) {
        Tab& t = tabs[i];
        const bool current = kind != ViewerKind::NONE && t.guid == guid;
        std::unique_ptr<AssetDocument>& doc = current ? document : t.document;
        const AssetRegistry::Entry* e = ctx.assets->find(t.guid);
        if (!e) {
            if (doc) doc->destroy(ctx);
            doc.reset();
            if (current) _close_current(ctx);
            tabs.erase(tabs.begin() + (std::ptrdiff_t)i);
            continue;
        }
        if (t.path != e->path) {
            t.path = e->path;
            if (doc) {
                doc->path = e->path;
                doc->_refresh_title();
            }
            if (current) {
                path = e->path;
                _title = path.filename().string();
            }
        }
        i++;
    }
}

void ResourceViewerPanel::reload(EditorContext& ctx)
{
    if (!document || document->dirty()) return;
    const ViewerKind k = kind;
    const Guid g = guid;
    const std::filesystem::path p = path;
    const OrbitCamera orbit = document->orbit;
    _close_current(ctx);
    if (open_document(ctx, k, g, p)) document->restore_view(orbit);
}

AnimationDocument* ResourceViewerPanel::animation() const
{
    return kind == ViewerKind::ANIMATION ? static_cast<AnimationDocument*>(document.get()) : nullptr;
}

ParticleDocument* ResourceViewerPanel::particle() const
{
    return kind == ViewerKind::PARTICLE ? static_cast<ParticleDocument*>(document.get()) : nullptr;
}

HumanDocument* ResourceViewerPanel::human() const
{
    return kind == ViewerKind::HUMAN ? static_cast<HumanDocument*>(document.get()) : nullptr;
}

MeshDocument* ResourceViewerPanel::mesh() const
{
    return kind == ViewerKind::MESH ? static_cast<MeshDocument*>(document.get()) : nullptr;
}

const RigPreview* ResourceViewerPanel::rig() const
{
    if (const MeshDocument* m = mesh()) return &m->rig_preview;
    if (const AnimationDocument* a = animation()) return &a->rig_preview;
    if (const HumanDocument* h = human()) return &h->rig_preview;
    return nullptr;
}

ViewportView* ResourceViewerPanel::view()
{
    const int tab = document ? _find_tab(guid) : -1;
    return tab >= 0 ? &tabs[tab].view : nullptr;
}

bool ResourceViewerPanel::studio_shown() const
{
    return (mesh() && mesh()->_character_shown) || (human() && human()->_framed);
}

void ResourceViewerPanel::_turn_light(ImVec2 p_min, ImVec2 p_max)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (!studio_shown() || glasshouse || io.WantTextInput || io.KeyCtrl || io.KeyAlt || !ImGui::IsKeyDown(ImGuiKey_L)) return;
    if (!ImGui::IsWindowHovered() || !ImGui::IsMouseHoveringRect(p_min, p_max)) return;
    if (io.KeyShift) {
        light_turn = glm::vec2(0.0f);
        return;
    }
    light_turn.x = std::fmod(light_turn.x + io.MouseDelta.x * LIGHT_TURN_SPEED, 360.0f);
    light_turn.y = glm::clamp(light_turn.y - io.MouseDelta.y * LIGHT_TURN_SPEED, -90.0f, 45.0f);
}

void ResourceViewerPanel::prepare_view(EditorContext& ctx)
{
    if (!document) return;
    AssetDocument& doc = *document;
    RenderView& target = ctx.renderer->main_view;
    const ViewportView* settings = view();
    const uint32_t debug_view = settings ? (uint32_t)std::clamp(settings->debug_view, 0, DEBUG_VIEW_COUNT - 1) : 0u;

    const bool studio = studio_shown();
    if (target.studio != studio || target.glasshouse != glasshouse) target.camera_cut_pending = true;
    target.studio = studio;
    target.glasshouse = glasshouse;
    target.studio_turn = light_turn;
    target.motion_blur = 0.0f;
    settings_apply_dev(DEBUG_VIEWS[debug_view].dev, target);
    if (ParticleDocument* p = particle()) p->show_state = settings && settings->overlay(ViewOverlay::PARTICLES);
    doc.draw_particles(target);

    EditorRenderPath* render_path = ctx.render_path;
    if (!render_path) return;
    const UiStyle& ui = ui_style();
    const ImVec4 gc = ui_vec4(ui.color.grid);
    const ImVec4 xc = ui_vec4(ui.color.axis_x);
    const ImVec4 zc = ui_vec4(ui.color.axis_z);
    render_path->grid.show_grid = doc.viewport.allow_grid && !studio;
    render_path->grid.show_axes = render_path->grid.show_grid;
    render_path->grid.grid_color = vec4(gc.x, gc.y, gc.z, gc.w);
    render_path->grid.axis_x_color = vec4(xc.x, xc.y, xc.z, xc.w);
    render_path->grid.axis_z_color = vec4(zc.x, zc.y, zc.z, zc.w);
    render_path->lines.mask = (uint32_t)DebugCategory::GENERAL | (uint32_t)DebugCategory::COLLISION | (uint32_t)DebugCategory::BONES;
    render_path->debug.view = debug_view;
    render_path->visibility.wireframe = settings && settings->wireframe;
    render_path->visibility.freeze = settings && settings->culling_paused;
    render_path->visibility.collect_stats = settings && settings->stats;

    const uint32_t slot = mesh() ? mesh()->highlighted_slot() : OutlineFeature::ALL_SLOTS;
    render_path->outline.enabled = slot != OutlineFeature::ALL_SLOTS && doc._preview_entity.index != Entity::INVALID_INDEX;
    render_path->outline.slot_filter = slot;
    render_path->outline.source_version = UINT64_MAX;
    render_path->outline.set_hover(false, vec2(0.0f));
    render_path->outline.set_rect(vec2(0.0f), vec2(1.0f));
    if (render_path->outline.enabled) render_path->outline.set_selection(&doc._preview_entity, 1);
}

void ResourceViewerPanel::draw_tools(EditorContext& ctx, ToolbarRow& r_row)
{
    AnimationDocument* anim = animation();
    if (!anim) return;
    r_row.gap();
    const float mesh_w = ImFloor(ImGui::GetFontSize() * MESH_FIELD_EMS);
    _draw_animation_controls(r_row, mesh_w);
    r_row.item(mesh_w);
    if (ImGui::BeginChild("##preview_mesh", ImVec2(mesh_w, ImGui::GetFrameHeight()), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground)) {
        asset_field(ctx, nullptr, "###viewer_preview_mesh", anim->preview_mesh, AssetType::MESH, "Preview Mesh");
    }
    ImGui::EndChild();
}

void ResourceViewerPanel::inspect(EditorContext& ctx)
{
    if (!ctx.selection) return;
    ctx.selection->clear();
    _seen_from = ctx.selection;
    _seen_selection = ctx.selection->version;
}

bool ResourceViewerPanel::scene_picked(EditorContext& ctx)
{
    if (!ctx.selection) return false;
    const bool changed = _seen_from == ctx.selection && _seen_selection != ctx.selection->version;
    _seen_from = ctx.selection;
    _seen_selection = ctx.selection->version;
    return changed && (!ctx.selection->empty() || ctx.selection->scene);
}

bool ResourceViewerPanel::dirty() const
{
    return document && document->dirty();
}

Error ResourceViewerPanel::save(EditorContext& ctx)
{
    return document ? document->save(ctx) : Error::OK;
}

void ResourceViewerPanel::draw_properties(EditorContext& ctx, PropertiesTab p_tab)
{
    if (!document) return;
    if (HumanDocument* h = human()) h->section = p_tab;
    if (Panel* details = document->details()) details->draw_contents(ctx);
}

void ResourceViewerPanel::draw_contents(EditorContext& ctx)
{
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 canvas_max(origin.x + avail.x, origin.y + avail.y);

    switch (kind) {
        case ViewerKind::NONE: _draw_empty(origin, canvas_max, "Double-click an asset to view it."); break;
        default: _draw_document_canvas(ctx, origin, canvas_max); break;
    }

    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void ResourceViewerPanel::_draw_empty(ImVec2 p_min, ImVec2 p_max, const char* p_text)
{
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    if (size.x < 1.0f || size.y < 1.0f) return;
    dl->AddRectFilled(p_min, p_max, ui.color.sunken);
    const ImVec2 ts = ImGui::CalcTextSize(p_text);
    dl->PushClipRect(p_min, p_max, true);
    dl->AddText(ImVec2(ImFloor(p_min.x + (size.x - ts.x) * 0.5f), ImFloor(p_min.y + (size.y - ts.y) * 0.5f)), ui.color.text_dim, p_text);
    dl->PopClipRect();
}

void ResourceViewerPanel::_draw_document_canvas(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    if (size.x < 2.0f || size.y < 2.0f || !document) return;
    AssetDocument& doc = *document;

    const ViewportView* settings = view();
    ctx.renderer->request_size((uint32_t)ImClamp(size.x, 1.0f, 8192.0f), (uint32_t)ImClamp(size.y, 1.0f, 8192.0f));

    debug_draw().clear();
    if (settings && settings->overlay(ViewOverlay::BONES)) {
        if (const HumanDocument* h = human()) h->draw_bones(debug_draw());
        else if (const RigPreview* r = rig()) r->draw_bones(debug_draw());
    }
    if (doc.viewport.debug_lines) doc.viewport.debug_lines(debug_draw());

    RenderView& main_view = ctx.renderer->main_view;
    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ui.color.viewport_back);
    const char* image = ctx.render_path && main_view._last_scene == &doc.preview ? ctx.render_path->ui.viewport_image(main_view.graph) : nullptr;
    RenderGraph::ImageResource* res = image ? main_view.graph.image_resource(image) : nullptr;
    if (res && res->image && res->image->state.layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        if (const VkDescriptorSet set = ctx.imgui->texture_cache.get(res->image->image_view)) ImGui::GetWindowDrawList()->AddImage((ImTextureID)set, p_min, p_max, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }

    _turn_light(p_min, p_max);
    doc.viewport.input(p_min, p_max);
    doc.on_tick(ctx);
    doc.tick(ctx, ImGui::GetIO().DeltaTime);

    const bool stats = settings && settings->stats && ctx.render_path;
    if (stats) Viewport::draw_stats(ctx, p_min, main_view, &ctx.render_path->visibility);
    const float header_h = stats ? ImGui::GetTextLineHeight() * 2.0f + ui.space.xs : 0.0f;
    if (const MeshDocument* m = mesh(); m && m->idle.ready) {
        _draw_mesh_strip(ImVec2(p_min.x, p_min.y + header_h));
        if (m->character && m->idle.caption) _draw_caption(m->idle.caption, p_min, p_max);
        return;
    }
    if (particle()) {
        _draw_particle_strip(ImVec2(p_min.x, p_min.y + header_h));
        return;
    }
    if (const HumanDocument* h = human()) {
        if (h->_framed) _draw_human_strip(ImVec2(p_min.x, p_min.y + header_h));
        if (const char* text = h->status() ? h->status() : h->idle.caption) _draw_caption(text, p_min, p_max);
        if (h->_framed) return;
    }
    if (stats || _title.empty()) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p_min, p_max, true);
    dl->AddText(ImVec2(p_min.x + ui.space.md, p_min.y + ui.space.md), ui.color.text_dim, _title.c_str());
    dl->PopClipRect();
}

void ResourceViewerPanel::_draw_particle_strip(ImVec2 p_origin)
{
    ParticleDocument* p = particle();
    if (!p) return;
    ToolStrip strip;
    strip.begin(p_origin);
    if (strip.button("##particle_single", ParticleDocument::ICON, "Single: one particle. Click again to reframe", !p->test.simulate)) {
        if (!p->test.simulate) p->reframe();
        p->set_simulate(false);
    }
    if (strip.button("##particle_simulate", ICON_FA_WIND, "Simulate: particles fall, blow and land. Click again to reframe", p->test.simulate)) {
        if (p->test.simulate) p->reframe();
        p->set_simulate(true);
    }
    strip.separator();
    if (p->test.simulate) {
        if (strip.button("##particle_play", p->playing ? ICON_FA_PAUSE : ICON_FA_PLAY, p->playing ? "Pause" : "Play", false)) p->playing = !p->playing;
        if (strip.button("##particle_restart", ICON_FA_ROTATE_LEFT, "Restart: clear all particles", false)) p->restart();
        if (strip.button("##particle_drop", ICON_FA_ANGLES_DOWN, "Drop 200 at once", false)) p->drop();
    } else if (strip.button("##particle_reroll", ICON_FA_DICE, "Reroll: new random leaf, size, bend and tint", false)) {
        p->reroll();
    }
    strip.end();
    if (const int tab = _find_tab(guid); tab >= 0) tabs[tab].particle = p->test;
}

void ResourceViewerPanel::_draw_caption(const char* p_text, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * CAPTION_SCALE;
    const float wrap = std::max((p_max.x - p_min.x) * 0.8f, 1.0f);
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, wrap, p_text);
    const ImVec2 at(std::floor((p_min.x + p_max.x - extent.x) * 0.5f), std::floor(p_max.y - extent.y - ui.space.md * 2.0f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p_min, p_max, true);
    dl->AddText(font, size, ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), p_text, nullptr, wrap);
    dl->AddText(font, size, at, IM_COL32_WHITE, p_text, nullptr, wrap);
    dl->PopClipRect();
}

static void _draw_face_buttons(ToolStrip& r_strip, CharacterIdle& r_idle)
{
    const char* tooltip = r_idle.face.has_expressions ? "Auto expressions: blend from one face to the next. Right-click to pick a face" : "Auto expressions: this mesh has no matching face shapes";
    const bool active = r_idle.face.has_expressions && (r_idle.cycle_expressions || r_idle.chosen_expression != FaceAnimator::NEUTRAL);
    if (r_strip.button("##face_expressions", ICON_FA_FACE_SMILE, tooltip, active, r_idle.face.has_expressions)) {
        r_idle.cycle_expressions = !r_idle.cycle_expressions;
        r_idle.chosen_expression = FaceAnimator::NEUTRAL;
    }
    ui_menu_push_style();
    if (r_idle.face.has_expressions && ImGui::BeginPopupContextItem("##expression_menu")) {
        if (ImGui::MenuItem("Auto", nullptr, r_idle.cycle_expressions)) {
            r_idle.cycle_expressions = true;
            r_idle.chosen_expression = FaceAnimator::NEUTRAL;
        }
        ImGui::Separator();
        for (uint32_t e = 0; e < FaceAnimator::EXPRESSION_COUNT; ++e) {
            if (!ImGui::MenuItem(FaceAnimator::EXPRESSION_NAMES[e], nullptr, !r_idle.cycle_expressions && r_idle.chosen_expression == e)) continue;
            r_idle.cycle_expressions = false;
            r_idle.chosen_expression = (FaceAnimator::Expression)e;
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Breathing")) {
            int32_t& chosen = r_idle.face.chosen_breathing;
            if (ImGui::MenuItem("From Face", nullptr, chosen == FaceAnimator::BREATHING_AUTO)) chosen = FaceAnimator::BREATHING_AUTO;
            ImGui::Separator();
            for (int32_t l = 0; l < (int32_t)Breathing::LEVEL_COUNT; ++l) {
                if (ImGui::MenuItem(Breathing::LEVEL_NAMES[l], nullptr, chosen == l)) chosen = l;
            }
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }
    ui_menu_pop_style();
    const char* talk_tooltip = r_idle.face.has_mouth ? "Talk: says a line that fits the current face" : "Talk: this mesh has no mouth shapes";
    if (r_strip.button("##face_talk", ICON_FA_COMMENT, talk_tooltip, r_idle.face.has_mouth && r_idle.talking, r_idle.face.has_mouth)) r_idle.talking = !r_idle.talking;
}

void ResourceViewerPanel::_draw_light_button(ToolStrip& r_strip)
{
    if (r_strip.button("##studio_light", ICON_FA_LIGHTBULB, "Light. In Studio, hold L and move the mouse to turn the light, Shift+L to reset", false)) ImGui::OpenPopup("##light_menu");
    ui_menu_push_style();
    if (ImGui::BeginPopup("##light_menu")) {
        if (ImGui::MenuItem("Studio", nullptr, !glasshouse)) glasshouse = false;
        if (ImGui::MenuItem("Glasshouse", nullptr, glasshouse)) glasshouse = true;
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Light", "Shift+L", false, !glasshouse && light_turn != glm::vec2(0.0f))) light_turn = glm::vec2(0.0f);
        ImGui::EndPopup();
    }
    ui_menu_pop_style();
}

void ResourceViewerPanel::_draw_human_strip(ImVec2 p_origin)
{
    HumanDocument* h = human();
    const int tab = _find_tab(guid);
    if (!h || tab < 0) return;
    ToolStrip strip;
    strip.begin(p_origin);
    _draw_face_buttons(strip, h->idle);
    _draw_light_button(strip);
    strip.end();
    _keep_face(tabs[tab], h->idle);
}

void ResourceViewerPanel::_draw_mesh_strip(ImVec2 p_origin)
{
    MeshDocument* m = mesh();
    const int tab = _find_tab(guid);
    if (!m || tab < 0) return;
    ToolStrip strip;
    strip.begin(p_origin);
    if (strip.button("##mesh_static", ICON_FA_CUBE, "Static. Click again to reframe", !m->character)) {
        if (!m->character) m->reframe();
        m->character = false;
    }
    if (strip.button("##mesh_character", ICON_FA_USER, "Character: idle motion, framed on the head. Click again to reframe", m->character)) {
        if (m->character) m->reframe();
        m->character = true;
    }
    if (m->character) {
        strip.separator();
        _draw_face_buttons(strip, m->idle);
        _draw_light_button(strip);
    }
    strip.end();
    tabs[tab].character = m->character;
    _keep_face(tabs[tab], m->idle);
}

void ResourceViewerPanel::_draw_animation_controls(ToolbarRow& r_bar, float p_reserve)
{
    AnimationDocument* anim = animation();
    if (!anim) return;
    ClipPlayer& player = anim->player;
    const float duration = anim->clip.duration;

    if (r_bar.button(player.playing ? ICON_FA_PAUSE "###anim_play" : ICON_FA_PLAY "###anim_play", player.playing ? "Pause" : "Play", false, duration > 0.0f)) {
        if (!player.playing && !anim->loop && player.time >= duration) player.time = 0.0f;
        player.playing = !player.playing;
    }
    if (r_bar.button(ICON_FA_REPEAT "##anim_loop", "Loop", anim->loop)) anim->loop = !anim->loop;

    char time[48];
    std::snprintf(time, sizeof(time), "%.2f / %.2fs", player.time, duration);
    const UiStyle& ui = ui_style();
    const float time_w = ImGui::CalcTextSize("000.00 / 000.00s").x;
    const float scrub_w = ImMax(SCRUB_MIN_W, r_bar.inner_max().x - r_bar.x - time_w - p_reserve - ui.header.pad_x - ui.header.item_gap * 2.0f);

    r_bar.item(scrub_w);
    float t = player.time;
    if (ImGui::SliderFloat("##anim_scrub", &t, 0.0f, ImMax(duration, 0.0001f), "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat)) player.time = t;
    if (ImGui::IsItemActivated()) {
        was_playing = player.playing;
        player.playing = false;
        scrubbing = true;
    }
    if (scrubbing && ImGui::IsItemDeactivated()) {
        player.playing = was_playing;
        scrubbing = false;
    }
    r_bar.text(time);
}

}
