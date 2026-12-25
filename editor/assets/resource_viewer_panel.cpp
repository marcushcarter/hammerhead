#include <editor/assets/resource_viewer_panel.h>
#include <core/assets/asset_common.h>
#include <core/assets/texture.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <drivers/imgui/imgui_driver.h>
#include <editor/documents/animation/animation_document.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <editor/assets/asset_field.h>
#include <editor/documents/document_manager.h>
#include <editor/documents/mesh/mesh_document.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/documents/scene/editor_selection.h>
#include <editor/ui/ui_widgets.h>
#include <core/base/strings.h>
#include <editor/ui/toolbar_row.h>
#include <editor/viewport/tool_strip.h>
#include <core/base/debug_draw.h>
#include <core/rendering/render_path/editor_render_path.h>
#include <core/settings/settings_apply.h>
#include <editor/ui/ui_style.h>
#include <toml++/toml.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hh {

using Image = drivers::DeviceDriverVulkan::Image;

static void _draw_checker(ImDrawList* p_dl, ImVec2 p_min, ImVec2 p_max, ImVec2 p_clip_min, ImVec2 p_clip_max)
{
    const ImVec2 v0(std::max(p_min.x, p_clip_min.x), std::max(p_min.y, p_clip_min.y));
    const ImVec2 v1(std::min(p_max.x, p_clip_max.x), std::min(p_max.y, p_clip_max.y));
    if (v0.x >= v1.x || v0.y >= v1.y) return;

    const float s = ResourceViewerPanel::CHECKER_SIZE;
    p_dl->AddRectFilled(v0, v1, IM_COL32(58, 58, 58, 255));
    const int x0 = (int)std::floor((v0.x - p_min.x) / s);
    const int y0 = (int)std::floor((v0.y - p_min.y) / s);
    const int x1 = (int)std::ceil((v1.x - p_min.x) / s);
    const int y1 = (int)std::ceil((v1.y - p_min.y) / s);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0 + ((x0 + y) & 1 ? 0 : 1); x < x1; x += 2) {
            const ImVec2 a(std::max(p_min.x + x * s, v0.x), std::max(p_min.y + y * s, v0.y));
            const ImVec2 b(std::min(p_min.x + (x + 1) * s, v1.x), std::min(p_min.y + (y + 1) * s, v1.y));
            p_dl->AddRectFilled(a, b, IM_COL32(84, 84, 84, 255));
        }
    }
}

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
    _release_views(ctx);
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
    inspecting = false;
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
    _release_views(ctx);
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
    return t.kind == ViewerKind::TEXTURE ? open_texture(ctx, g, p) : open_document(ctx, t.kind, g, p);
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

bool ResourceViewerPanel::open_texture(EditorContext& ctx, Guid p_guid, const std::filesystem::path& p_path)
{
    if (kind == ViewerKind::TEXTURE && guid == p_guid) return true;
    _park(ctx);
    if (_find_tab(p_guid) < 0) tabs.push_back({ ViewerKind::TEXTURE, p_guid, p_path, nullptr });
    kind = ViewerKind::TEXTURE;
    guid = p_guid;
    path = p_path;
    _title = p_path.filename().string();
    channels = TextureViewer::CHANNEL_ALL;
    zoom = 1.0f;
    pan = ImVec2(0.0f, 0.0f);
    _fit_pending = true;

    std::string usage;
    _source.clear();
    try {
        const toml::table tbl = toml::parse_file(p_path.string());
        usage = tbl[asset_type_section(AssetType::TEXTURE)]["usage"].value_or(std::string());
        _source = tbl["import"]["source"].value_or(std::string());
    } catch (const toml::parse_error&) {}
    std::error_code ec;
    const uintmax_t bytes = ctx.project ? std::filesystem::file_size(ctx.project->content_path(p_guid), ec) : 0;
    _disk_size = ec ? 0 : (uint64_t)bytes;
    normal_view = usage == texture_usage_name(TextureUsage::NORMAL);
    return true;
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
    doc->viewport.drag.can_pan = p_kind == ViewerKind::MESH;
    doc->viewport.drag.can_zoom = p_kind == ViewerKind::MESH || p_kind == ViewerKind::PARTICLE;
    document = std::move(doc);
    const bool first_open = tab < 0 || tabs[tab].restored;
    if (tab < 0) tabs.push_back({ p_kind, p_guid, p_path, nullptr });
    else tabs[tab].restored = false;
    if (first_open) {
        if (p_kind == ViewerKind::MESH) static_cast<MeshDocument&>(*document).detect_character = true;
    } else if (p_kind == ViewerKind::MESH) {
        MeshDocument& m = static_cast<MeshDocument&>(*document);
        m.character = tabs[tab].character;
        m.idle.cycle_expressions = tabs[tab].cycle_expressions;
        m.idle.chosen_expression = (FaceAnimator::Expression)tabs[tab].chosen_expression;
        m.idle.talking = tabs[tab].talking;
        m.idle.face.chosen_breathing = tabs[tab].chosen_breathing;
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
    _release_views(ctx);
    kind = ViewerKind::NONE;
    guid = {};
    path.clear();
    _title.clear();
    inspecting = false;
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

MeshDocument* ResourceViewerPanel::mesh() const
{
    return kind == ViewerKind::MESH ? static_cast<MeshDocument*>(document.get()) : nullptr;
}

const RigPreview* ResourceViewerPanel::rig() const
{
    if (const MeshDocument* m = mesh()) return &m->rig_preview;
    if (const AnimationDocument* a = animation()) return &a->rig_preview;
    return nullptr;
}

ViewportView* ResourceViewerPanel::view()
{
    const int tab = document ? _find_tab(guid) : -1;
    return tab >= 0 ? &tabs[tab].view : nullptr;
}

void ResourceViewerPanel::prepare_view(EditorContext& ctx)
{
    if (!document) return;
    AssetDocument& doc = *document;
    RenderView& target = ctx.renderer->main_view;
    const ViewportView* settings = view();
    const uint32_t debug_view = settings ? (uint32_t)std::clamp(settings->debug_view, 0, DEBUG_VIEW_COUNT - 1) : 0u;

    const bool studio = kind == ViewerKind::MESH && mesh()->_character_shown;
    if (target.studio != studio) target.camera_cut_pending = true;
    target.studio = studio;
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
    if (kind == ViewerKind::TEXTURE) _draw_texture_tools(ctx, r_row);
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
    if (kind == ViewerKind::NONE) return;
    inspecting = true;
    if (ctx.selection && !ctx.selection->empty()) ctx.selection->clear();
    if (ctx.selection) _seen_selection = ctx.selection->version;
}

void ResourceViewerPanel::sync_inspect(EditorContext& ctx)
{
    if (kind == ViewerKind::NONE) {
        inspecting = false;
        return;
    }
    if (!ctx.selection || ctx.selection->version == _seen_selection) return;
    _seen_selection = ctx.selection->version;
    if (!ctx.selection->empty() || ctx.selection->scene) inspecting = false;
}

bool ResourceViewerPanel::dirty() const
{
    return document && document->dirty();
}

Error ResourceViewerPanel::save(EditorContext& ctx)
{
    return document ? document->save(ctx) : Error::OK;
}

void ResourceViewerPanel::draw_properties(EditorContext& ctx)
{
    if (kind == ViewerKind::TEXTURE) {
        _draw_texture_info(ctx);
        return;
    }
    if (!document) return;
    if (Panel* details = document->details()) details->draw_contents(ctx);
}

void ResourceViewerPanel::_draw_texture_info(EditorContext& ctx)
{
    ui_field_push_style();
    if (ui_category("Info")) {
        ImGui::Text("Name: %s", _title.c_str());
        ImGui::Text("Type: Texture");
        if (_disk_size) ImGui::Text("Disk Size: %s", fmt_bytes(_disk_size));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Source: %s", _source.empty() ? "None" : _source.c_str());
        ImGui::PopTextWrapPos();
        if (const Texture* tex = texture(ctx)) {
            const Image& image = tex->image;
            char format[64];
            TextureViewer::format_name(image.format, format, sizeof(format));
            ImGui::Text("Resolution: %u x %u", image.extent.width, image.extent.height);
            ImGui::Text("Format: %s", format);
            ImGui::Text("Mips: %u", image.mip_levels);
            ImGui::Text("Memory: %s", fmt_bytes(image.mem_req.size));
        } else {
            ImGui::TextDisabled("Not loaded");
        }
    }
    ui_category_flush();
    ui_field_pop_style();
}

const Texture* ResourceViewerPanel::texture(EditorContext& ctx) const
{
    return kind == ViewerKind::TEXTURE && ctx.renderer ? ctx.renderer->resources.textures.get(guid) : nullptr;
}

uint8_t ResourceViewerPanel::visible_channels(EditorContext& ctx) const
{
    const Texture* tex = texture(ctx);
    if (!tex) return 0;
    const uint8_t mask = channels & TextureViewer::channel_mask(TextureViewer::channel_count(tex->image.format));
    return normal_view ? mask | TextureViewer::VIEW_NORMAL : mask;
}

void ResourceViewerPanel::draw_contents(EditorContext& ctx)
{
    const Texture* tex = texture(ctx);
    const VkImage image = tex ? tex->image.image : VK_NULL_HANDLE;
    if (image != _image) {
        _release_views(ctx);
        _image = image;
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 canvas_max(origin.x + avail.x, origin.y + avail.y);

    switch (kind) {
        case ViewerKind::TEXTURE: _draw_texture_canvas(ctx, origin, canvas_max); break;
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

void ResourceViewerPanel::_draw_texture_tools(EditorContext& ctx, ToolbarRow& r_bar)
{
    static constexpr const char* LABELS[4] = { "R##channel_r", "G##channel_g", "B##channel_b", "A##channel_a" };
    static constexpr const char* TIPS[4] = { "Red", "Green", "Blue", "Alpha" };
    const Texture* tex = texture(ctx);
    const uint8_t available = tex ? TextureViewer::channel_mask(TextureViewer::channel_count(tex->image.format)) : 0;

    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t bit = (uint8_t)(1u << i);
        const bool enabled = (available & bit) != 0;
        if (r_bar.button(LABELS[i], enabled ? TIPS[i] : "Not in this texture", enabled && (channels & bit), enabled)) channels ^= bit;
    }
    r_bar.gap();
    if (tex) {
        char info[64];
        std::snprintf(info, sizeof(info), "%ux%u  %.0f%%", tex->image.extent.width, tex->image.extent.height, zoom * 100.0f);
        r_bar.text(info);
    }
}

void ResourceViewerPanel::_draw_texture_canvas(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 size(p_max.x - p_min.x, p_max.y - p_min.y);
    if (size.x < 1.0f || size.y < 1.0f) return;

    const Texture* tex = texture(ctx);
    if (!tex) {
        _draw_empty(p_min, p_max, "Texture is not loaded.");
        return;
    }
    _draw_checker(dl, p_min, p_max, p_min, p_max);

    const Image& image = tex->image;
    const float w = (float)image.extent.width;
    const float h = (float)image.extent.height;
    if (w < 1.0f || h < 1.0f) return;
    const ImVec2 center(p_min.x + size.x * 0.5f, p_min.y + size.y * 0.5f);

    ImGui::SetCursorScreenPos(p_min);
    ImGui::InvisibleButton("##texture_canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemActive()) {
        pan.x += io.MouseDelta.x;
        pan.y += io.MouseDelta.y;
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) _fit_pending = true;

    if (_fit_pending) {
        zoom = std::clamp(std::min(size.x / w, size.y / h), MIN_ZOOM, MAX_ZOOM);
        pan = ImVec2(0.0f, 0.0f);
        _fit_pending = false;
    }

    if (hovered && io.MouseWheel != 0.0f) {
        const float next = std::clamp(zoom * std::pow(ZOOM_STEP, io.MouseWheel), MIN_ZOOM, MAX_ZOOM);
        const ImVec2 rel((io.MousePos.x - center.x - pan.x) / zoom, (io.MousePos.y - center.y - pan.y) / zoom);
        pan.x = io.MousePos.x - center.x - rel.x * next;
        pan.y = io.MousePos.y - center.y - rel.y * next;
        zoom = next;
    }

    const ImVec2 p0(std::floor(center.x + pan.x - w * zoom * 0.5f), std::floor(center.y + pan.y - h * zoom * 0.5f));
    const ImVec2 p1(p0.x + w * zoom, p0.y + h * zoom);

    dl->PushClipRect(p_min, p_max, true);
    const TextureViewer& viewer = *ctx.texture_viewer;
    const VkSampler sampler = zoom >= 1.0f ? viewer.sampler_nearest.sampler : viewer.sampler_linear.sampler;
    const VkDescriptorSet set = ctx.imgui->texture_cache.get(_view(ctx, image), sampler);
    if (set) dl->AddImage((ImTextureID)set, p0, p1);
    dl->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f), ui.color.line);
    if (!_title.empty()) dl->AddText(ImVec2(p_min.x + ui.space.md, p_min.y + ui.space.md), ui.color.text_dim, _title.c_str());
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
    if (const RigPreview* r = rig(); r && settings && settings->overlay(ViewOverlay::BONES)) r->draw_bones(debug_draw());
    if (doc.viewport.debug_lines) doc.viewport.debug_lines(debug_draw());

    RenderView& main_view = ctx.renderer->main_view;
    ImGui::GetWindowDrawList()->AddRectFilled(p_min, p_max, ui.color.viewport_back);
    const char* image = ctx.render_path && main_view._last_scene == &doc.preview ? ctx.render_path->ui.viewport_image(main_view.graph) : nullptr;
    RenderGraph::ImageResource* res = image ? main_view.graph.image_resource(image) : nullptr;
    if (res && res->image && res->image->state.layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        if (const VkDescriptorSet set = ctx.imgui->texture_cache.get(res->image->image_view)) ImGui::GetWindowDrawList()->AddImage((ImTextureID)set, p_min, p_max, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }

    doc.viewport.input(p_min, p_max);
    if (doc.viewport.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) inspect(ctx);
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
        CharacterIdle& idle = m->idle;
        const char* tooltip = idle.face.has_expressions ? "Auto expressions: blend from one face to the next. Right-click to pick a face" : "Auto expressions: this mesh has no matching face shapes";
        strip.separator();
        const bool active = idle.face.has_expressions && (idle.cycle_expressions || idle.chosen_expression != FaceAnimator::NEUTRAL);
        if (strip.button("##mesh_expressions", ICON_FA_FACE_SMILE, tooltip, active, idle.face.has_expressions)) {
            idle.cycle_expressions = !idle.cycle_expressions;
            idle.chosen_expression = FaceAnimator::NEUTRAL;
        }
        ui_menu_push_style();
        if (idle.face.has_expressions && ImGui::BeginPopupContextItem("##expression_menu")) {
            if (ImGui::MenuItem("Auto", nullptr, idle.cycle_expressions)) {
                idle.cycle_expressions = true;
                idle.chosen_expression = FaceAnimator::NEUTRAL;
            }
            ImGui::Separator();
            for (uint32_t e = 0; e < FaceAnimator::EXPRESSION_COUNT; ++e) {
                if (!ImGui::MenuItem(FaceAnimator::EXPRESSION_NAMES[e], nullptr, !idle.cycle_expressions && idle.chosen_expression == e)) continue;
                idle.cycle_expressions = false;
                idle.chosen_expression = (FaceAnimator::Expression)e;
            }
            ImGui::Separator();
            if (ImGui::BeginMenu("Breathing")) {
                int32_t& chosen = idle.face.chosen_breathing;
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
        const char* talk_tooltip = idle.face.has_mouth ? "Talk: says a line that fits the current face" : "Talk: this mesh has no mouth shapes";
        if (strip.button("##mesh_talk", ICON_FA_COMMENT, talk_tooltip, idle.face.has_mouth && idle.talking, idle.face.has_mouth)) idle.talking = !idle.talking;
    }
    strip.end();
    tabs[tab].character = m->character;
    tabs[tab].cycle_expressions = m->idle.cycle_expressions;
    tabs[tab].chosen_expression = m->idle.chosen_expression;
    tabs[tab].talking = m->idle.talking;
    tabs[tab].chosen_breathing = m->idle.face.chosen_breathing;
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

VkImageView ResourceViewerPanel::_view(EditorContext& ctx, const Image& p_image)
{
    const uint8_t mask = visible_channels(ctx);
    for (const View& v : _views) {
        if (v.mask == mask) return v.view;
    }
    const VkImageView view = ctx.texture_viewer->create_view(p_image, -1, mask);
    if (view) _views.push_back({ view, mask });
    return view;
}

void ResourceViewerPanel::_release_views(EditorContext& ctx)
{
    if (ctx.texture_viewer) {
        for (const View& v : _views) ctx.texture_viewer->retire(ctx, v.view);
    }
    _views.clear();
    _image = VK_NULL_HANDLE;
}

}
