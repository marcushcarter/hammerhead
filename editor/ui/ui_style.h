#pragma once
#include <imgui.h>
#include <cstdint>

namespace hh {

struct UiStyle
{
    /*****************/
    /**** PALETTE ****/
    /*****************/

    struct Palette {
        uint32_t EDITOR_BORDER = 0x0d0e10ff;
        uint32_t TOPBAR = 0x0d0e10ff;
        uint32_t BACK = 0x24262aff;
        uint32_t HEADER = 0x1e2023ff;
        uint32_t SECTION_HEAD = 0x33363cff;
        uint32_t SECTION_BACK = 0x2c2f34ff;
        uint32_t GROUP = 0x00000040;
        uint32_t OUTLINER_BACK = 0x24262aff;
        uint32_t VIEWPORT_BACK = 0x1a1f27ff;
        uint32_t PANEL = 0x24262aff;
        uint32_t PANEL_OUTLINE = 0xffffff0d;
        uint32_t OUTLINE = 0x3a3e45ff;
        uint32_t SEPARATOR = 0xffffff14;
        uint32_t EMBOSS = 0x00000026;
        uint32_t TEXT = 0xcdd0d5ff;
        uint32_t TEXT_HI = 0xffffffff;
        uint32_t TEXT_DIM = 0x80868fff;
        uint32_t TEXT_STATUS = 0x80868fff;
        uint32_t TEXT_CURSOR = 0x3d8bfdff;
        uint32_t LINK = 0x5a9dfdff;
        uint32_t NUM = 0x1c1e21ff;
        uint32_t NUM_HOVER = 0x26292dff;
        uint32_t NUM_ACTIVE = 0x16181bff;
        uint32_t TEXT_FIELD = 0x1c1e21ff;
        uint32_t TEXT_FIELD_HOVER = 0x26292dff;
        uint32_t TEXT_FIELD_ACTIVE = 0x16181bff;
        uint32_t MENU = 0x17181bff;
        uint32_t MENU_HOVER = 0x2a2d32ff;
        uint32_t TOOLBAR_ITEM = 0x17181bff;
        uint32_t PULLDOWN_TEXT = 0xcdd0d5ff;
        uint32_t PULLDOWN_HOVER = 0xffffff14;
        uint32_t MENU_BACK = 0x2c2f34ff;
        uint32_t MENU_BACK_OUTLINE = 0x3a3e45ff;
        uint32_t MENU_ITEM_TEXT = 0xcdd0d5ff;
        uint32_t MENU_ITEM_DIM = 0x80868fff;
        uint32_t TOOLTIP = 0x2c2f34ff;
        uint32_t TOOLTIP_OUTLINE = 0x3a3e45ff;
        uint32_t ACCENT = 0x3d8bfdff;
        uint32_t ACCENT_HOVER = 0x5a9dfdff;
        uint32_t ACCENT_SELECT = 0x3d8bfd40;
        uint32_t ACCENT_DROP = 0x3d8bfd33;
        uint32_t TAB = 0x1a1c1fff;
        uint32_t TAB_HOVER = 0x222428ff;
        uint32_t TAB_ACTIVE = 0x24262aff;
        uint32_t LIST_HOVER = 0xffffff10;
        uint32_t LIST_SELECTED = 0x3d6fb8ff;
        uint32_t LIST_ACTIVE = 0x3d8bfdff;
        uint32_t ROW_ALTERNATE = 0xffffff0f;
        uint32_t SCROLL = 0x3a3e45ff;
        uint32_t SCROLL_HOVER = 0x4a4f57ff;
        uint32_t SCROLL_ACTIVE = 0x5a606aff;
        uint32_t AXIS_X = 0xe5484dff;
        uint32_t AXIS_Y = 0x46a758ff;
        uint32_t AXIS_Z = 0x3d8bfdff;
        uint32_t AXIS_W = 0xf5a524ff;
        uint32_t STATE_ERROR = 0xe5484dff;
        uint32_t STATE_WARNING = 0xf5a524ff;
        uint32_t STATE_SUCCESS = 0x46a758ff;
        uint32_t STATE_INFO = 0x3d8bfdff;
        uint32_t GRID = 0x3a3e45ff;
        uint32_t VIEW_SELECT = 0xffa31aff;
        uint32_t VIEW_ACTIVE = 0xffa31aff;
        uint32_t ICON_SCENE = 0xcdd0d5ff;
        uint32_t ICON_COLLECTION = 0xffffffff;
        uint32_t ICON_OBJECT = 0xe19658ff;
        uint32_t ICON_OBJECT_DATA = 0x1fd1b2ff;
        uint32_t ICON_MODIFIER = 0x74a2ffff;
        uint32_t ICON_SHADING = 0xcc6670ff;
        uint32_t ICON_FOLDER = 0xccad63ff;
        uint32_t CHECK = 0xffffffff;
        uint32_t TOOLBAR = 0x1e2023ff;
        uint32_t SEARCH = 0x121315ff;
        uint32_t SEARCH_BORDER = 0x121315ff;
        uint32_t ACTIVE_ICON = 0xffffffff;
        uint32_t TOOL_HOVER = 0x2f3236ff;
        uint32_t VIEW_HEADER = 0x1e2023ff;
        uint32_t VIEW_BAR = 0x1e2023ff;
        uint32_t STATS_TEXT = 0xffffff99;
        uint32_t PLAY_BORDER = 0xff8a1eff;
        uint32_t GRID_LINE = 0x2a2d32ff;
    };

    /*****************/
    /**** TOKENS *****/
    /*****************/

    float scale = 1.0f;
    float unit = 18.0f;
    float row = 30.0f;

    struct Typography {
        float size = 16.5f;
        float icon_size = 15.0f;
        float icon_offset_y = 1.0f;
        ImFont* mono = nullptr;
    };

    struct Space {
        float xxs = 2.0f;
        float xs = 3.0f;
        float sm = 4.0f;
        float md = 6.0f;
        float lg = 8.0f;
        float xl = 10.0f;
        float xxl = 12.0f;
        float xxxl = 16.0f;
        float huge = 20.0f;
    };

    struct Radius {
        float none = 0.0f;
        float sm = 3.0f;
        float md = 4.0f;
        float lg = 5.0f;
        float xl = 6.0f;
        float pill = 0.0f;
    };

    struct Stroke {
        float hairline = 1.0f;
        float thin = 1.5f;
        float thick = 2.0f;
    };

    struct Alpha {
        float disabled = 0.376f;
        float overlay_active = 0.51f;
        float faint = 0.2f;
        float selection = 0.2f;
        float category_fill = 0.45f;
    };

    /*****************/
    /**** COLORS *****/
    /*****************/

    struct Colors {
        ImU32 sunken;
        ImU32 chrome;
        ImU32 hover;
        ImU32 panel;
        ImU32 field;
        ImU32 line;
        ImU32 field_hover;
        ImU32 field_active;
        ImU32 field_pressed;

        ImU32 editor_border;
        ImU32 topbar;
        ImU32 topbar_hover;
        ImU32 header;
        ImU32 header_hover;
        ImU32 outliner_back;
        ImU32 viewport_back;
        ImU32 panel_sub;
        ImU32 outline;
        ImU32 emboss;
        ImU32 text_field;
        ImU32 text_field_hover;
        ImU32 text_field_active;
        ImU32 menu_field;
        ImU32 menu_field_hover;
        ImU32 menu_back;
        ImU32 menu_outline;
        ImU32 menu_text;
        ImU32 menu_dim;
        ImU32 pulldown_text;
        ImU32 tab;
        ImU32 tab_hover;
        ImU32 tab_active;
        ImU32 list_hover;
        ImU32 list_selected;
        ImU32 list_active;
        ImU32 row_alternate;

        ImU32 text;
        ImU32 text_hi;
        ImU32 text_dim;

        ImU32 accent;
        ImU32 accent_soft;
        ImU32 accent_soft_hover;
        ImU32 accent_soft_active;
        ImU32 accent_hover;
        ImU32 accent_active;
        ImU32 selection;

        ImU32 drop_fill;
        ImU32 drop_line;

        ImU32 success;
        ImU32 success_soft;
        ImU32 success_soft_hover;
        ImU32 success_soft_active;
        ImU32 success_text;
        ImU32 warning;
        ImU32 danger;
        ImU32 danger_strong;
        ImU32 danger_soft;
        ImU32 danger_soft_active;
        ImU32 notice;
        ImU32 favorite;
        ImU32 folder;
        ImU32 asset_mesh;
        ImU32 asset_material;
        ImU32 asset_texture;
        ImU32 asset_skeleton;
        ImU32 asset_animation;
        ImU32 asset_overlay;
        ImU32 asset_scene;
        ImU32 asset_terrain;
        ImU32 asset_template;
        ImU32 asset_particle;
        ImU32 asset_human;

        ImU32 code_keyword;
        ImU32 code_type;
        ImU32 code_number;
        ImU32 code_comment;
        ImU32 code_preprocessor;
        ImU32 code_helper;
        ImU32 code_builtin;

        ImU32 overlay;
        ImU32 overlay_hover;
        ImU32 overlay_active;
        ImU32 overlay_label;

        ImU32 gizmo_x;
        ImU32 gizmo_y;
        ImU32 gizmo_z;
        ImU32 gizmo_center;
        ImU32 gizmo_hot;

        ImU32 category_header;
        ImU32 category_header_hover;
        ImU32 category_line;
        ImU32 axis_x;
        ImU32 axis_y;
        ImU32 axis_z;
        ImU32 axis_w;
        ImU32 axis_text;

        ImU32 shadow;
        ImU32 shadow_text;
        ImU32 transparent;

        ImU32 viz_neutral;
        ImU32 viz_barrier;
        ImU32 viz_hovered;
        ImU32 viz_cursor;
        ImU32 viz_stripe_even;
        ImU32 viz_stripe_odd;
        ImU32 viz_label;
        ImU32 viz_ok;
        ImU32 viz_warn;
        ImU32 viz_full;
        ImU32 viz_wait;
        ImU32 viz_frame_marker;
        ImU32 viz_submit;

        ImU32 grid;
        ImU32 stats_text;
        ImU32 play_border;
        ImU32 check;
        ImU32 toolbar;
        ImU32 search;
        ImU32 search_border;
        ImU32 active_icon;
        ImU32 tool_hover;
        ImU32 view_header;
        ImU32 view_bar;
        ImU32 group;
        ImU32 grid_line;
        ImU32 search_match;
    };

    /*****************/
    /** COMPONENTS ***/
    /*****************/

    struct Base {
        ImVec2 window_padding;
        ImVec2 frame_padding;
        ImVec2 item_spacing;
        ImVec2 item_inner_spacing;
        ImVec2 cell_padding;
        float indent;
        float scrollbar_size;
        float scrollbar_rounding;
        float grab_min_size;
        float window_rounding;
        float frame_rounding;
        float popup_rounding;
        float grab_rounding;
        float tab_rounding;
        float window_border;
        float popup_border;
        float frame_border;
    };

    struct Menu {
        ImVec2 padding;
        float rounding;
        float border;
        float popup_offset;
    };

    struct Splitter {
        float gap;
        float hit;
        float line_width;
        float grip_half_width;
        float grip_length;
    };

    struct Property {
        float label_ratio;
        float label_ratio_wide;
        float row_label_width;
        float section_gap;
    };

    struct Toolbar {
        float height;
        float main_height;
        float padding_x;
    };

    struct Header {
        float height;
        float pad_x;
        float item_gap;
        float group_gap;
        float rounding;
        float menu_pad_x;
        float dropdown_arrow;
    };

    struct PanelBox {
        float margin_x;
        float margin_top;
        float gap;
        float rounding;
        float header_height;
        float body_pad_y;
        float grip_dot;
        float grip_spacing;
    };

    struct PanelFrame {
        ImVec2 padding;
        float header_height;
        float header_pad_x;
    };

    struct ViewportFrame {
        float play_border;
    };

    struct Titlebar {
        float height;
        float search_width;
        ImVec2 menu_padding;
        float menu_height;
        float menu_gap;
        float tab_inset_x;
        float tab_height;
        float tab_top_space;
        float tab_pad_x;
        float tab_rounding;
        float tab_inner_spacing;
        float logo_margin;
        float logo_rounding;
        float menu_offset_x;
        float title_margin;
        float stats_margin;
        float caption_width;
        float caption_glyph;
        float caption_glyph_offset;
        float caption_stroke;
    };

    struct Dock {
        float gap;
        float rounding;
        float header_height;
        float header_pad;
        float tab_width;
        float drop_edge;
        float drop_split;
        float drag_threshold;
        float min_side;
        float min_center;
        float body_pad;
    };

    struct ToolStrip {
        float button;
        float margin;
        float pad;
        float gap;
        float rounding;
    };

    struct Section {
        float gap;
        float rounding;
        float body_pad_y;
        float content_pad;
    };

    struct Overlay {
        float margin;
        float spacing;
        float group_gap;
        float rounding;
    };

    struct Timeline {
        float padding_x;
        float gap;
        float track_thickness;
        float knob_radius;
    };

    struct Outliner {
        float pad_x;
        float row_pad_y;
        float cell_pad_x;
        float icon_width_scale;
        float icon_gap;
        float box_gap;
        float rename_pad_x;
        float arrow_scale;
        float arrow_offset_scale;
        ImVec2 padding;
    };

    struct Details {
        float header_pad_y;
        float header_indent;
        float button_inset;
        float arrow_x;
        float arrow_scale;
        float line;
        float axis_tab_width;
        float axis_gap;
    };

    struct ListRow {
        float height;
        float spacing;
        float rounding;
        float pad;
        float thumb_rounding;
        float star_stroke;
        float subtitle_scale;
        float subtitle_gap;
    };

    struct ProjectManager {
        float inspector_width;
        float filter_width;
        float sort_width;
        float chip_pad_x;
        float row_height;
        float row_pad_x;
        float row_gap;
        float row_accent_bar;
        float thumb_size;
        float thumb_rounding;
        float hero_height;
        ImVec2 inspector_padding;
        float title_font_size;
        float action_height;
        float action_gap;
        float modal_width;
        float browse_width;
        float button_width;
    };

    struct Settings {
        float nav_width;
        float nav_item_height;
        float content_padding;
        float content_max_width;
    };

    struct AssetPicker {
        float width;
        float max_height;
        float thumbnail_size;
    };

    struct AssetTooltip {
        float thumbnail_size;
        float thumbnail_rounding;
        float path_wrap_width;
    };

    struct Bones {
        float joint_radius;
        float bone_thickness;
    };

    struct ImportDialog {
        float width;
        // float height;
        // float min_width;
        // float min_height;
        float max_height_ratio;
        float button_width;
    };

    struct AssetBrowser {
        float row_pad_y;
        float chevron_width;
        float icon_gap;
        float crumb_gap;
        float item_icon;
        float item_pad;
        float item_text_top;
        float item_subtitle_gap;
        float progress_height;
        ImVec2 grid_spacing;
        float splitter;
        float min_side;
        float divider_shadow;
        float layout_flip_ratio;
        float card_width;
        float card_gap;
        float card_pad;
        float card_icon_scale;
        float list_row_pad;
        float list_icon_scale;
    };

    struct Profiler {
        float lane_gap;
        float section_height;
        float pass_height;
        float barrier_height;
        float draw_height;
        float bar_inset;
        float bar_rounding;
        float label_pad;
        float label_min_width;
        float ruler_text_pad;
        ImVec2 status_pad;
        float cursor_stroke;
        float side_panel_ratio;
        float plot_aspect;
        float lane_header_height;
        float zone_height;
        float section_gap;
        float marker_stroke;
    };

    struct DataTable {
        float column_xs;
        float column_sm;
        float column_md;
        float column_lg;
        float button_width;
        float bar_rounding;
        float block_gap;
    };

    struct Gizmo {
        float arrow_ratio;
        float ring_scale;
        float scale_handle_scale;
        float axis_thickness;
        float ring_thickness;
        float head_length;
        float head_width;
        float handle_size;
        float center_radius;
        float label_offset;
        float hit_tolerance;
        float drag_alpha;
    };

    Palette pal;

    Typography font;
    Space space;
    Radius radius;
    Stroke stroke;
    Alpha alpha;

    Colors color;

    Base base;
    Menu menu;
    Splitter splitter;
    Property property;
    Toolbar toolbar;
    Header header;
    PanelBox panel_box;
    PanelFrame panel;
    ViewportFrame viewport;
    Titlebar titlebar;
    Dock dock;
    ToolStrip tool_strip;
    Section section;
    Overlay overlay;
    Timeline timeline;
    Outliner outliner;
    Details details;
    ListRow list_row;
    ProjectManager project_manager;
    Settings settings;
    AssetTooltip asset_tooltip;
    AssetPicker asset_picker;
    Bones bones;
    ImportDialog import_dialog;
    AssetBrowser asset_browser;
    Profiler profiler;
    DataTable data_table;
    Gizmo gizmo;

    void build();
    void apply_to_imgui() const;

    void _build_components();
    void _build_colors();
};

UiStyle& ui_style();

ImU32 ui_with_alpha(ImU32 p_color, float p_alpha);
ImVec4 ui_hex4(uint32_t p_rgba);
ImU32 ui_hex(uint32_t p_rgba);
ImVec4 ui_hex4_over(uint32_t p_rgba, uint32_t p_background);
ImU32 ui_hex_over(uint32_t p_rgba, uint32_t p_background);
ImVec4 ui_vec4(ImU32 p_color);

}
