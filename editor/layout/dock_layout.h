#pragma once
#include <editor/application/editor_context.h>
#include <editor/layout/panel.h>
#include <drivers/toml/toml_helpers.h>
#include <imgui.h>
#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hh {

enum class DockZone : uint8_t { LEFT_TOP, LEFT_BOTTOM, RIGHT_TOP, RIGHT_BOTTOM, BOTTOM, COUNT };

const char* to_string(DockZone p_zone);
DockZone dock_zone_from_string(std::string_view p_name, DockZone p_fallback);

struct DockLayout
{
    static constexpr int VERSION = 7;
    static constexpr size_t ZONES = (size_t)DockZone::COUNT;

    struct Slot {
        Panel* panel = nullptr;
        DockZone zone = DockZone::LEFT_TOP;
        bool open = true;
    };

    struct Sizes {
        float left_w = 300.0f;
        float right_w = 340.0f;
        float bottom_h = 240.0f;
        float left_split = 0.5f;
        float right_split = 0.45f;
    };

    struct Rect {
        ImVec2 min = ImVec2(0.0f, 0.0f);
        ImVec2 max = ImVec2(0.0f, 0.0f);
        bool contains(ImVec2 p_point) const { return p_point.x >= min.x && p_point.y >= min.y && p_point.x < max.x && p_point.y < max.y; }
    };

    struct Target {
        Rect rect;
        DockZone zone = DockZone::LEFT_TOP;
    };

    struct Move {
        Panel* panel = nullptr;
        DockZone zone = DockZone::LEFT_TOP;
    };

    std::vector<Slot> slots;
    std::vector<Slot> document_slots;
    std::unordered_map<std::string, DockZone> document_zones;
    bool document_locked = false;
    Panel* center = nullptr;
    Sizes sizes;

    std::array<Rect, ZONES> _wells;
    std::array<bool, ZONES> _visible = {};
    Rect _center;
    Panel* _dragging = nullptr;
    Panel* _close = nullptr;
    Move _pending;

    void add(Panel* p_panel, DockZone p_zone, bool p_open = true);
    void set_document(const std::vector<Slot>& p_slots, bool p_locked);
    DockZone document_zone(const Panel* p_panel, DockZone p_fallback) const;
    void open(Panel* p_panel);
    bool is_open(const Panel* p_panel) const;
    void reset(const std::vector<Slot>& p_defaults);
    uint64_t hash() const;
    toml::table save() const;
    void load(const toml::table& p_tbl);

    template <class F> void _each(F&& f)
    {
        for (Slot& s : slots) if (s.open) f(s);
        for (Slot& s : document_slots) if (s.open) f(s);
    }
    Slot* _find(std::string_view p_name);
    bool _has(DockZone p_zone) const;
    Panel* _occupant(DockZone p_zone);
    bool _is_document(const Slot& p_slot) const;
    void _move(Panel* p_panel, DockZone p_zone);

    std::vector<Target> _targets() const;
    static TabEdge _tab_edge(DockZone p_zone);
    float _min_height(DockZone p_zone);
    void _draw_drag();
    void _draw_menu(DockZone p_zone, Panel& r_panel);
    void _draw_well(EditorContext& ctx, DockZone p_zone, Rect p_rect);
    void _draw_center(EditorContext& ctx, Rect p_rect);
    void _draw_column(EditorContext& ctx, DockZone p_top, DockZone p_bottom, float& r_split, Rect p_rect, const char* p_id);
    void draw(EditorContext& ctx, ImVec2 p_min, ImVec2 p_max);
};

}
