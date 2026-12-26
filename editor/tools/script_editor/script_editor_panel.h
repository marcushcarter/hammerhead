#pragma once
#include <editor/layout/panel.h>
#include <editor/tools/script_editor/particle_script_compiler.h>
#include <editor/tools/script_editor/script_language.h>
#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <string>
#include <vector>

struct ImGuiInputTextCallbackData;

namespace hh {

struct ParticleDocument;

struct ScriptEditorPanel : Panel
{
    using Messages = std::vector<ParticleScriptCompiler::Message>;
    static constexpr size_t ERROR_ROWS = 5;

    struct HeldBracket {
        int open = 0;
        int tail = 0;
    };

    static constexpr int POPUP_ROWS = 8;
    static constexpr double CHECK_DELAY_S = 0.4;

    std::string* _code = nullptr;
    std::string _seen;
    size_t _length = 0;

    ScriptLanguage language;
    std::vector<ScriptSymbol> _items;
    std::string _insert;
    std::vector<HeldBracket> _held;
    double _edit_time = -1.0;
    uint32_t _prefix = 0;
    int _cursor = 0;
    int _change = 0;
    int _choice = 0;
    int _hovered_item = -1;
    bool _edited = false;
    bool _toggle_comment = false;
    bool _has_cursor = false;
    bool _refocus = false;
    bool _typing = false;
    bool _moved = false;
    bool _over_popup = false;
    bool _popup_press = false;
    bool _completions_above = false;

    static ParticleDocument* particle(EditorContext& ctx);
    static void add_script(ParticleDocument& r_document);

    void _hold_bracket(ImGuiInputTextCallbackData* p_data);
    void _edit_brackets(ImGuiInputTextCallbackData* p_data);
    void _comment_lines(ImGuiInputTextCallbackData* p_data);
    static int _on_text(ImGuiInputTextCallbackData* p_data);
    void _insert_help(const ScriptHelp& p_help);
    void _draw_help(ToolbarRow& r_row);
    void _close_popup();
    void _accept(int p_item);
    void _update_suggestions(const std::string& p_code, bool p_active);
    static ImU32 _color(ScriptTokenKind p_kind);
    static ImVec2 _position(const std::string& p_code, uint32_t p_at, ImVec2 p_origin);
    void _draw_code(const std::string& p_code, const Messages* p_messages, ImVec2 p_min, ImVec2 p_max, ImVec2 p_origin, ImDrawList* dl, bool p_hovered);
    void _draw_completions(const std::string& p_code, ImVec2 p_origin);
    void _draw_call(const std::string& p_code, ImVec2 p_origin);
    void _draw_text(ParticleDocument& r_document, const Messages* p_messages, ImVec2 p_size);
    void _draw_lines(const std::string& p_code, const Messages* p_messages, ImVec2 p_min, ImVec2 p_max, float p_text_y);
    void _draw_errors(const Messages& p_messages, float p_height);
    void _draw_empty(ParticleDocument* p_document);

    const char* name() const override { return "Script"; }
    const char* icon() const override { return ICON_FA_CODE; }
    ImVec2 window_padding() const override { return ImVec2(0.0f, 0.0f); }
    ImGuiWindowFlags window_flags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }
    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
