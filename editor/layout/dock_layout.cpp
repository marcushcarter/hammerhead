#include <editor/layout/dock_layout.h>
#include <core/base/hash.h>
#include <editor/ui/ui_widgets.h>
#include <editor/ui/ui_style.h>
#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

namespace hh {

static constexpr const char* ZONE_LABELS[] = { "Left Top", "Left Bottom", "Right Top", "Right Bottom", "Bottom" };
static_assert(std::size(ZONE_LABELS) == DockLayout::ZONES);

const char* to_string(DockZone p_zone)
{
    switch (p_zone) {
        case DockZone::LEFT_TOP: return "LeftTop";
        case DockZone::LEFT_BOTTOM: return "LeftBottom";
        case DockZone::RIGHT_TOP: return "RightTop";
        case DockZone::RIGHT_BOTTOM: return "RightBottom";
        case DockZone::BOTTOM: return "Bottom";
        case DockZone::COUNT: break;
    }
    return "LeftTop";
}

DockZone dock_zone_from_string(std::string_view p_name, DockZone p_fallback)
{
    for (size_t i = 0; i < DockLayout::ZONES; i++) {
        if (p_name == to_string((DockZone)i)) return (DockZone)i;
    }
    return p_fallback;
}

static DockLayout::Rect _inset(DockLayout::Rect p_rect, float p_by)
{
    return { ImVec2(p_rect.min.x + p_by, p_rect.min.y + p_by), ImVec2(p_rect.max.x - p_by, p_rect.max.y - p_by) };
}

void DockLayout::add(Panel* p_panel, DockZone p_zone, bool p_open)
{
    slots.push_back({ p_panel, p_zone, p_open });
}

void DockLayout::set_document(const std::vector<Slot>& p_slots, bool p_locked)
{
    document_slots = p_slots;
    document_locked = p_locked;
}

DockZone DockLayout::document_zone(const Panel* p_panel, DockZone p_fallback) const
{
    const auto it = document_zones.find(p_panel->name());
    return it == document_zones.end() ? p_fallback : it->second;
}

void DockLayout::open(Panel* p_panel)
{
    for (Slot& s : slots) if (s.panel == p_panel) s.open = true;
}

bool DockLayout::is_open(const Panel* p_panel) const
{
    for (const Slot& s : slots) if (s.panel == p_panel) return s.open;
    return false;
}

void DockLayout::reset(const std::vector<Slot>& p_defaults)
{
    sizes = {};
    slots = p_defaults;
    document_zones.clear();
    _pending = {};
    _dragging = nullptr;
}

uint64_t DockLayout::hash() const
{
    uint64_t h = HASH_FNV_OFFSET;
    h = hash_fnv_step(h, (uint64_t)(sizes.left_w * 4.0f));
    h = hash_fnv_step(h, (uint64_t)(sizes.right_w * 4.0f));
    h = hash_fnv_step(h, (uint64_t)(sizes.bottom_h * 4.0f));
    h = hash_fnv_step(h, (uint64_t)(sizes.left_split * 1000.0f));
    h = hash_fnv_step(h, (uint64_t)(sizes.right_split * 1000.0f));
    for (const Slot& s : slots) h = hash_fnv_step(hash_fnv_step(h, (uint64_t)s.zone), s.open ? 1u : 0u);
    for (const auto& [name, zone] : document_zones) h = hash_fnv_step(h, (uint64_t)zone);
    return h;
}

toml::table DockLayout::save() const
{
    toml::table t;
    t.insert_or_assign("version", (int64_t)VERSION);
    t.insert_or_assign("left_width", (double)sizes.left_w);
    t.insert_or_assign("right_width", (double)sizes.right_w);
    t.insert_or_assign("bottom_height", (double)sizes.bottom_h);
    t.insert_or_assign("left_split", (double)sizes.left_split);
    t.insert_or_assign("right_split", (double)sizes.right_split);
    toml::table zones;
    toml::table opened;
    for (const Slot& s : slots) {
        zones.insert_or_assign(s.panel->name(), std::string(to_string(s.zone)));
        opened.insert_or_assign(s.panel->name(), s.open);
    }
    for (const auto& [name, zone] : document_zones) zones.insert_or_assign(name, std::string(to_string(zone)));
    t.insert_or_assign("panels", std::move(zones));
    t.insert_or_assign("panels_open", std::move(opened));
    return t;
}

void DockLayout::load(const toml::table& p_tbl)
{
    if ((int)p_tbl["version"].value_or((int64_t)-1) != VERSION) return;
    sizes.left_w = (float)p_tbl["left_width"].value_or((double)sizes.left_w);
    sizes.right_w = (float)p_tbl["right_width"].value_or((double)sizes.right_w);
    sizes.bottom_h = (float)p_tbl["bottom_height"].value_or((double)sizes.bottom_h);
    sizes.left_split = (float)p_tbl["left_split"].value_or((double)sizes.left_split);
    sizes.right_split = (float)p_tbl["right_split"].value_or((double)sizes.right_split);
    for (Slot& s : slots) {
        if (auto z = p_tbl["panels"][s.panel->name()].value<std::string>()) s.zone = dock_zone_from_string(*z, s.zone);
        if (auto o = p_tbl["panels_open"][s.panel->name()].value<bool>()) s.open = *o;
    }
    if (const toml::table* zones = p_tbl["panels"].as_table()) {
        for (const auto& [key, value] : *zones) {
            const std::string name(key.str());
            if (_find(name)) continue;
            if (auto z = value.value<std::string>()) document_zones[name] = dock_zone_from_string(*z, DockZone::LEFT_TOP);
        }
    }
}

DockLayout::Slot* DockLayout::_find(std::string_view p_name)
{
    for (Slot& s : slots) if (p_name == s.panel->name()) return &s;
    return nullptr;
}

bool DockLayout::_has(DockZone p_zone) const
{
    for (const Slot& s : slots) if (s.open && s.zone == p_zone) return true;
    for (const Slot& s : document_slots) if (s.open && s.zone == p_zone) return true;
    return false;
}

bool DockLayout::_is_document(const Slot& p_slot) const
{
    return &p_slot >= document_slots.data() && &p_slot < document_slots.data() + document_slots.size();
}

Panel* DockLayout::_occupant(DockZone p_zone)
{
    for (const Slot& s : document_slots) if (s.open && s.zone == p_zone) return s.panel;
    for (const Slot& s : slots) if (s.open && s.zone == p_zone) return s.panel;
    return nullptr;
}

void DockLayout::_move(Panel* p_panel, DockZone p_zone)
{
    DockZone from = p_zone;
    bool found = false;
    _each([&](Slot& s) {
        if (s.panel != p_panel || found) return;
        from = s.zone;
        found = true;
    });
    if (!found || from == p_zone) return;
    const auto place = [&](Slot& r_slot, DockZone p_to) {
        r_slot.zone = p_to;
        if (_is_document(r_slot)) document_zones[r_slot.panel->name()] = p_to;
    };
    _each([&](Slot& s) {
        if (s.panel == p_panel) place(s, p_zone);
        else if (s.zone == p_zone) place(s, from);
    });
}

std::vector<DockLayout::Target> DockLayout::_targets() const
{
    const UiStyle& ui = ui_style();
    std::vector<Target> out;
    const Rect c = _center;
    const float edge_w = ImFloor((c.max.x - c.min.x) * ui.dock.drop_edge);
    const float edge_h = ImFloor((c.max.y - c.min.y) * ui.dock.drop_edge);

    const auto column = [&](DockZone p_top, DockZone p_bottom, Rect p_edge) {
        const bool top = _visible[(size_t)p_top];
        const bool bottom = _visible[(size_t)p_bottom];
        if (!top && !bottom) {
            out.push_back({ p_edge, p_top });
            return;
        }
        if (top && bottom) {
            out.push_back({ _wells[(size_t)p_top], p_top });
            out.push_back({ _wells[(size_t)p_bottom], p_bottom });
            return;
        }
        const DockZone have = top ? p_top : p_bottom;
        const Rect r = _wells[(size_t)have];
        const float split = ImFloor((r.max.y - r.min.y) * ui.dock.drop_split);
        if (top) {
            out.push_back({ { r.min, ImVec2(r.max.x, r.max.y - split) }, p_top });
            out.push_back({ { ImVec2(r.min.x, r.max.y - split), r.max }, p_bottom });
        } else {
            out.push_back({ { r.min, ImVec2(r.max.x, r.min.y + split) }, p_top });
            out.push_back({ { ImVec2(r.min.x, r.min.y + split), r.max }, p_bottom });
        }
    };

    column(DockZone::LEFT_TOP, DockZone::LEFT_BOTTOM, { c.min, ImVec2(c.min.x + edge_w, c.max.y) });
    column(DockZone::RIGHT_TOP, DockZone::RIGHT_BOTTOM, { ImVec2(c.max.x - edge_w, c.min.y), c.max });
    if (_visible[(size_t)DockZone::BOTTOM]) out.push_back({ _wells[(size_t)DockZone::BOTTOM], DockZone::BOTTOM });
    else out.push_back({ { ImVec2(c.min.x + edge_w, c.max.y - edge_h), ImVec2(c.max.x - edge_w, c.max.y) }, DockZone::BOTTOM });
    return out;
}

TabEdge DockLayout::_tab_edge(DockZone p_zone)
{
    if (p_zone == DockZone::BOTTOM) return TabEdge::TOP;
    return p_zone == DockZone::LEFT_TOP || p_zone == DockZone::LEFT_BOTTOM ? TabEdge::RIGHT : TabEdge::LEFT;
}

float DockLayout::_min_height(DockZone p_zone)
{
    const Panel* panel = _occupant(p_zone);
    const bool side = panel && _tab_edge(p_zone) != TabEdge::TOP;
    return ui_style().dock.min_side + (side ? PanelTabs::height(panel->tab_count) : 0.0f);
}

void DockLayout::_draw_drag()
{
    if (!_dragging) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        _dragging = nullptr;
        return;
    }
    const UiStyle& ui = ui_style();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const std::vector<Target> targets = _targets();
    const Target* hit = nullptr;
    for (const Target& t : targets) {
        if (t.rect.contains(mouse)) {
            hit = &t;
            break;
        }
    }

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const float r = ui.dock.rounding;
    for (const Target& t : targets) {
        const Rect a = _inset(t.rect, ui.dock.gap);
        if (&t == hit) fg->AddRectFilled(a.min, a.max, ui.color.drop_fill, r);
        fg->AddRect(a.min, a.max, &t == hit ? ui.color.drop_line : ui_with_alpha(ui.color.drop_line, ui.alpha.faint), r, 0, ui.stroke.thick);
    }
    const char* icon = _dragging->icon() ? _dragging->icon() : ICON_FA_SQUARE;
    const float s = ui.dock.tab_width;
    const ImVec2 a(mouse.x + s * 0.5f, mouse.y + s * 0.5f);
    const ImVec2 b(a.x + s, a.y + s);
    fg->AddRectFilled(a, b, ui.color.header, ui.radius.md);
    ui_text_centered(fg, a, b, ui.color.text, icon);
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
    ui_grab_cursor();

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (hit) _pending = { _dragging, hit->zone };
        _dragging = nullptr;
    }
}

void DockLayout::_draw_menu(DockZone p_zone, Panel& r_panel)
{
    ui_menu_push_style();
    if (ImGui::BeginPopup("##well_menu")) {
        ImGui::TextDisabled("%s", r_panel.name());
        ImGui::Separator();
        for (size_t z = 0; z < ZONES; z++) {
            if (ImGui::MenuItem(ZONE_LABELS[z], nullptr, (DockZone)z == p_zone) && (DockZone)z != p_zone) _pending = { &r_panel, (DockZone)z };
        }
        if (r_panel.closable()) {
            ImGui::Separator();
            if (ImGui::MenuItem("Close")) _close = &r_panel;
        }
        ImGui::EndPopup();
    }
    ui_menu_pop_style();
}

void DockLayout::_draw_well(EditorContext& ctx, DockZone p_zone, Rect p_rect)
{
    const UiStyle& ui = ui_style();
    _wells[(size_t)p_zone] = p_rect;
    _visible[(size_t)p_zone] = true;
    Panel* panel = _occupant(p_zone);
    if (!panel) return;
    const Rect r = _inset(p_rect, ImFloor(ui.dock.gap * 0.5f));
    bool document = false;
    for (const Slot& s : document_slots) document |= s.open && s.panel == panel;

    ImGui::PushID(to_string(p_zone));
    const bool lock = document && document_locked;
    PanelHeaderResult res;
    panel->tab_edge = _tab_edge(p_zone);
    if (lock) ImGui::BeginDisabled();
    panel_frame(ctx, *panel, r.min, r.max, true, &res);
    if (lock) ImGui::EndDisabled();
    if (res.dragged && !_dragging) _dragging = panel;
    if (res.context) ImGui::OpenPopup("##well_menu");
    _draw_menu(p_zone, *panel);
    ImGui::PopID();
}

void DockLayout::_draw_center(EditorContext& ctx, Rect p_rect)
{
    const UiStyle& ui = ui_style();
    _center = p_rect;
    if (!center) return;
    const Rect r = _inset(p_rect, ImFloor(ui.dock.gap * 0.5f));
    ImGui::PushID("##center");
    panel_frame(ctx, *center, r.min, r.max, false);
    ImGui::PopID();
}

void DockLayout::_draw_column(EditorContext& ctx, DockZone p_top, DockZone p_bottom, float& r_split, Rect p_rect, const char* p_id)
{
    const bool top = _has(p_top);
    const bool bottom = _has(p_bottom);
    if (!(top && bottom)) {
        _draw_well(ctx, top ? p_top : p_bottom, p_rect);
        return;
    }
    const float h = ImMax(1.0f, p_rect.max.y - p_rect.min.y);
    const float min_top = _min_height(p_top);
    const float min_bottom = _min_height(p_bottom);
    const bool fits = min_top + min_bottom <= h;
    const float lo = fits ? min_top : ImFloor(h * min_top / (min_top + min_bottom));
    const float hi = fits ? h - min_bottom : lo;
    float top_h = ImClamp(ImFloor(h * r_split + 0.5f), lo, hi);
    if (h * r_split < lo - 1.0f || h * r_split > hi + 1.0f) r_split = top_h / h;
    float split = p_rect.min.y + top_h;
    const SplitterState s = ui_edge_splitter(p_id, SplitAxis::Y, ImVec2(p_rect.min.x, split), ImVec2(p_rect.max.x, split));
    if (s.active) {
        top_h = ImClamp(ImFloor(top_h + s.delta), lo, hi);
        r_split = top_h / h;
        split = p_rect.min.y + top_h;
    }
    _draw_well(ctx, p_top, { p_rect.min, ImVec2(p_rect.max.x, split) });
    _draw_well(ctx, p_bottom, { ImVec2(p_rect.min.x, split), p_rect.max });
}

void DockLayout::draw(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max)
{
    const UiStyle& ui = ui_style();
    const float outer = ImFloor(ui.dock.gap * 0.5f);
    const ImVec2 origin(p_min.x + outer, p_min.y);
    const ImVec2 end(p_max.x - outer, p_max.y - outer);
    _visible = {};

    const bool left = _has(DockZone::LEFT_TOP) || _has(DockZone::LEFT_BOTTOM);
    const bool right = _has(DockZone::RIGHT_TOP) || _has(DockZone::RIGHT_BOTTOM);
    const bool bottom = _has(DockZone::BOTTOM);
    const float min_side = ui.dock.min_side;
    const float min_center = ui.dock.min_center;

    const float avail_w = ImMax(1.0f, end.x - origin.x);
    const float max_side = ImMax(min_side, avail_w - min_center);
    const auto clamp_sides = [&] {
        if (right) sizes.right_w = ImClamp(sizes.right_w, min_side, ImMax(min_side, max_side - (left ? min_side : 0.0f)));
        if (left) sizes.left_w = ImClamp(sizes.left_w, min_side, ImMax(min_side, max_side - (right ? sizes.right_w : 0.0f)));
    };
    clamp_sides();
    const float body_h = ImMax(1.0f, end.y - origin.y);
    const bool left_split = _has(DockZone::LEFT_TOP) && _has(DockZone::LEFT_BOTTOM);
    const bool right_split = _has(DockZone::RIGHT_TOP) && _has(DockZone::RIGHT_BOTTOM);
    bool corner_hot = false;
    const auto corner = [&](const char* p_id, ImVec2 p_point) {
        ImGuiContext& g = *GImGui;
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImGuiID id = window->GetID(p_id);
        const float half = ui.splitter.hit * 2.0f;
        ImVec2 delta(0.0f, 0.0f);
        if (g.ActiveId == id) {
            ImGui::KeepAliveID(id);
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                delta = ImVec2(g.IO.MousePos.x - window->StateStorage.GetFloat(id), g.IO.MousePos.y - window->StateStorage.GetFloat(id + 1));
                corner_hot = true;
            } else {
                ImGui::ClearActiveID();
            }
        } else if (g.ActiveId == 0 && ImGui::IsMouseHoveringRect(ImVec2(p_point.x - half, p_point.y - half), ImVec2(p_point.x + half, p_point.y + half), false) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy)) {
            corner_hot = true;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ImGui::SetActiveID(id, window);
        }
        if (g.ActiveId == id) {
            window->StateStorage.SetFloat(id, g.IO.MousePos.x);
            window->StateStorage.SetFloat(id + 1, g.IO.MousePos.y);
        }
        return delta;
    };
    const float bottom_y = end.y - ImFloor(sizes.bottom_h);
    if (left) {
        const float x = origin.x + ImFloor(sizes.left_w);
        if (left_split) {
            const ImVec2 d = corner("##corner_left", ImVec2(x, origin.y + ImFloor(body_h * sizes.left_split)));
            sizes.left_w += d.x;
            sizes.left_split += d.y / body_h;
        }
        if (bottom) {
            const ImVec2 d = corner("##corner_left_bottom", ImVec2(x, bottom_y));
            sizes.left_w += d.x;
            sizes.bottom_h -= d.y;
        }
    }
    if (right) {
        const float x = end.x - ImFloor(sizes.right_w);
        if (right_split) {
            const ImVec2 d = corner("##corner_right", ImVec2(x, origin.y + ImFloor(body_h * sizes.right_split)));
            sizes.right_w -= d.x;
            sizes.right_split += d.y / body_h;
        }
        if (bottom) {
            const ImVec2 d = corner("##corner_right_bottom", ImVec2(x, bottom_y));
            sizes.right_w -= d.x;
            sizes.bottom_h -= d.y;
        }
    }
    clamp_sides();
    if (left) {
        const float x = origin.x + ImFloor(sizes.left_w);
        const SplitterState s = ui_edge_splitter("##split_left", SplitAxis::X, ImVec2(x, origin.y), ImVec2(x, end.y));
        if (s.active) sizes.left_w += s.delta;
    }
    if (right) {
        const float x = end.x - ImFloor(sizes.right_w);
        const SplitterState s = ui_edge_splitter("##split_right", SplitAxis::X, ImVec2(x, origin.y), ImVec2(x, end.y));
        if (s.active) sizes.right_w -= s.delta;
    }
    clamp_sides();
    const float cx0 = origin.x + (left ? ImFloor(sizes.left_w) : 0.0f);
    const float cx1 = end.x - (right ? ImFloor(sizes.right_w) : 0.0f);

    float cy1 = end.y;
    if (bottom) {
        const float max_bottom = ImMax(min_side, body_h - min_center);
        sizes.bottom_h = ImClamp(sizes.bottom_h, min_side, max_bottom);
        const float y = end.y - ImFloor(sizes.bottom_h);
        const SplitterState s = ui_edge_splitter("##split_bottom", SplitAxis::Y, ImVec2(cx0, y), ImVec2(cx1, y));
        if (s.active) sizes.bottom_h = ImClamp(sizes.bottom_h - s.delta, min_side, max_bottom);
        cy1 = end.y - ImFloor(sizes.bottom_h);
    }

    _draw_center(ctx, { ImVec2(cx0, origin.y), ImVec2(cx1, cy1) });
    if (bottom) _draw_well(ctx, DockZone::BOTTOM, { ImVec2(cx0, cy1), ImVec2(cx1, end.y) });
    if (left) _draw_column(ctx, DockZone::LEFT_TOP, DockZone::LEFT_BOTTOM, sizes.left_split, { origin, ImVec2(cx0, end.y) }, "##left_split");
    if (right) _draw_column(ctx, DockZone::RIGHT_TOP, DockZone::RIGHT_BOTTOM, sizes.right_split, { ImVec2(cx1, origin.y), end }, "##right_split");
    if (corner_hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    _draw_drag();

    if (_close) {
        for (Slot& s : slots) if (s.panel == _close) s.open = false;
        _close = nullptr;
    }
    if (_pending.panel) {
        _move(_pending.panel, _pending.zone);
        _pending = {};
    }
}

}
