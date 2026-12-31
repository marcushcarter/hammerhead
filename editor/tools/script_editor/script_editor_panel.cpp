#include <editor/tools/script_editor/script_editor_panel.h>
#include <editor/assets/browser/resource_viewer_panel.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>

namespace hh {

ParticleDocument* ScriptEditorPanel::particle(EditorContext& ctx)
{
    return ctx.resource_viewer ? ctx.resource_viewer->particle() : nullptr;
}

void ScriptEditorPanel::add_script(ParticleDocument& r_document)
{
    if (r_document.asset.code.empty()) r_document.asset.code = ParticleProgram::default_code();
}

void ScriptEditorPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    ParticleDocument* p = particle(ctx);
    if (p && !p->asset.code.empty()) _draw_help(r_row);
    if (p && ctx.particle_scripts) r_row.text(ctx.particle_scripts->status(ctx, p->guid, p->asset.code));
}

static char _closing(char p_open)
{
    return p_open == '(' ? ')' : p_open == '[' ? ']' : p_open == '{' ? '}' : '\0';
}

static void _insert_after(ImGuiInputTextCallbackData* p_data, const char* p_text)
{
    const int cursor = p_data->CursorPos;
    p_data->InsertChars(cursor, p_text);
    p_data->CursorPos = p_data->SelectionStart = p_data->SelectionEnd = cursor;
}

void ScriptEditorPanel::_hold_bracket(ImGuiInputTextCallbackData* p_data)
{
    const int cursor = p_data->CursorPos;
    const char close = cursor > 0 ? _closing(p_data->Buf[cursor - 1]) : '\0';
    const char next = cursor < p_data->BufTextLen ? p_data->Buf[cursor] : '\n';
    if (!close || !std::strchr(" \t\n)]};,", next)) return;
    const char text[2] = { close, '\0' };
    _insert_after(p_data, text);
    _held.push_back({ cursor - 1, p_data->BufTextLen - cursor });
}

void ScriptEditorPanel::_edit_brackets(ImGuiInputTextCallbackData* p_data)
{
    const ImGuiIO& io = ImGui::GetIO();
    const int cursor = p_data->CursorPos;
    if ((io.KeyCtrl && !io.KeyAlt) || (_change != 1 && _change != -1)) {
        _held.clear();
        return;
    }
    const bool at_held = !_held.empty() && p_data->BufTextLen - _held.back().tail == cursor;
    if (_change == -1) {
        if (at_held && _held.back().open == cursor) {
            p_data->DeleteChars(cursor, 1);
            _held.pop_back();
        }
        return;
    }
    if (cursor == 0) return;
    const char typed = p_data->Buf[cursor - 1];
    if (at_held && typed == p_data->Buf[cursor]) {
        p_data->DeleteChars(cursor - 1, 1);
        p_data->CursorPos = p_data->SelectionStart = p_data->SelectionEnd = cursor;
        _held.pop_back();
    } else if (_closing(typed) && !language.in_comment(_seen, (uint32_t)cursor - 1)) {
        _hold_bracket(p_data);
    }
}

void ScriptEditorPanel::_comment_lines(ImGuiInputTextCallbackData* p_data)
{
    struct Line {
        int text = 0;
        bool blank = false;
    };
    const auto at = [&](int i) { return i < p_data->BufTextLen ? p_data->Buf[i] : '\n'; };
    int cursor = p_data->CursorPos;
    int from = p_data->SelectionStart;
    int to = p_data->SelectionEnd;
    const bool selected = from != to;
    int start = selected ? ImMin(from, to) : cursor;
    int end = selected ? ImMax(from, to) : cursor;
    if (selected && at(end - 1) == '\n') end--;
    while (start > 0 && at(start - 1) != '\n') start--;

    std::vector<Line> lines;
    std::vector<int> starts;
    int indent = INT_MAX;
    bool all_blank = true;
    bool commented = true;
    for (int i = start; i <= end;) {
        Line line{ i };
        while (at(line.text) == ' ' || at(line.text) == '\t') line.text++;
        line.blank = at(line.text) == '\n';
        if (!line.blank) {
            all_blank = false;
            indent = ImMin(indent, line.text - i);
            commented &= at(line.text) == '/' && at(line.text + 1) == '/';
        }
        lines.push_back(line);
        starts.push_back(i);
        while (at(i) != '\n') i++;
        i++;
    }
    const bool remove = commented && !all_blank;
    for (size_t n = lines.size(); n-- > 0;) {
        const Line& line = lines[n];
        if (line.blank && !all_blank) continue;
        if (remove) {
            const int count = at(line.text + 2) == ' ' ? 3 : 2;
            p_data->DeleteChars(line.text, count);
            for (int* p : { &cursor, &from, &to }) if (*p > line.text) *p = ImMax(line.text, *p - count);
        } else {
            const int where = all_blank ? line.text : starts[n] + indent;
            p_data->InsertChars(where, "// ");
            for (int* p : { &cursor, &from, &to }) if (*p > where || (!selected && *p == where)) *p += 3;
        }
    }
    p_data->CursorPos = cursor;
    p_data->SelectionStart = selected ? from : cursor;
    p_data->SelectionEnd = selected ? to : cursor;
}

int ScriptEditorPanel::_on_text(ImGuiInputTextCallbackData* p_data)
{
    ScriptEditorPanel& panel = *static_cast<ScriptEditorPanel*>(p_data->UserData);
    if (p_data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        panel._code->resize((size_t)p_data->BufTextLen);
        p_data->Buf = panel._code->data();
        return 0;
    }

    if (p_data->EventFlag == ImGuiInputTextFlags_CallbackAlways) {
        if (panel._toggle_comment) {
            panel._toggle_comment = false;
            panel._comment_lines(p_data);
            panel._held.clear();
            panel._close_popup();
            panel._typing = false;
            panel._edit_time = ImGui::GetTime();
            panel._length = (size_t)p_data->BufTextLen;
        } else if (!panel._insert.empty()) {
            if (panel._refocus) p_data->CursorPos = ImClamp(panel._cursor, 0, p_data->BufTextLen);
            panel._refocus = false;
            const int count = ImMin((int)panel._prefix, p_data->CursorPos);
            p_data->DeleteChars(p_data->CursorPos - count, count);
            p_data->InsertChars(p_data->CursorPos, panel._insert.c_str());
            p_data->ClearSelection();
            if (panel._insert.back() == '(') panel._hold_bracket(p_data);
            panel._insert.clear();
            panel._typing = true;
            panel._edit_time = ImGui::GetTime();
            panel._length = (size_t)p_data->BufTextLen;
        } else if (p_data->CursorPos != panel._cursor || p_data->HasSelection()) {
            panel._close_popup();
            panel._typing = false;
            std::erase_if(panel._held, [&](const HeldBracket& h) { return p_data->CursorPos <= h.open || p_data->CursorPos > p_data->BufTextLen - h.tail; });
        }
        panel._cursor = p_data->CursorPos;
        panel._has_cursor = true;
        return 0;
    }

    const int cursor = p_data->CursorPos;
    panel._change = p_data->BufTextLen - (int)panel._length;
    const bool typed = panel._change == 1 && cursor > 0;
    if (typed && p_data->Buf[cursor - 1] == '\t' && ImGui::IsKeyPressed(ImGuiKey_Tab)) {
        p_data->DeleteChars(cursor - 1, 1);
        p_data->InsertChars(cursor - 1, "    ");
    } else if (typed && p_data->Buf[cursor - 1] == '\n' && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
        int start = cursor - 1;
        while (start > 0 && p_data->Buf[start - 1] != '\n') start--;
        int end = start;
        while (end < cursor - 1 && p_data->Buf[end] == ' ') end++;
        std::string indent((size_t)(end - start), ' ');
        const std::string outer = "\n" + indent;
        const bool block = cursor > 1 && p_data->Buf[cursor - 2] == '{';
        if (block) indent += "    ";
        if (!indent.empty()) p_data->InsertChars(cursor, indent.c_str());
        if (block && p_data->CursorPos < p_data->BufTextLen && p_data->Buf[p_data->CursorPos] == '}') {
            _insert_after(p_data, outer.c_str());
            panel._held.clear();
        }
    } else {
        panel._edit_brackets(p_data);
    }
    panel._length = (size_t)p_data->BufTextLen;
    panel._cursor = p_data->CursorPos;
    panel._edited = true;
    panel._edit_time = ImGui::GetTime();
    return 0;
}

void ScriptEditorPanel::_insert_help(const ScriptHelp& p_help)
{
    _insert = p_help.insert;
    _prefix = 0;
    _refocus = true;
}

void ScriptEditorPanel::_draw_help(ToolbarRow& r_row)
{
    const UiStyle& ui = ui_style();
    language.load(APP_SHADER_DIR);
    if (r_row.icon("##script_help", ICON_FA_CIRCLE_QUESTION, "What you can use in a script")) ImGui::OpenPopup("##script_help_list");
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(vp->WorkSize.x * 0.8f, vp->WorkSize.y * 0.6f));
    ui_context_menu_push_style();
    const bool open = ImGui::BeginPopup("##script_help_list");
    ui_context_menu_pop_style();
    if (!open) return;

    float name_w = 0.0f;
    float text_w = 0.0f;
    for (const ScriptHelp& h : language.help) {
        name_w = ImMax(name_w, ImGui::CalcTextSize(h.label.c_str()).x);
        text_w = ImMax(text_w, ImGui::CalcTextSize(h.text.c_str()).x);
    }
    const float gap = ImGui::GetFontSize() * 1.5f;
    const std::string* group = nullptr;
    for (size_t i = 0; i < language.help.size(); i++) {
        const ScriptHelp& h = language.help[i];
        if (!group || *group != h.group) {
            if (group) ui_spacing();
            ImGui::TextDisabled("%s", h.group.c_str());
            group = &h.group;
        }
        ImGui::PushID((int)i);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::Selectable("##insert", false, ImGuiSelectableFlags_None, ImVec2(name_w + gap + text_w, 0.0f));
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s\n%s", h.signature.c_str(), _has_cursor ? "Click to insert at the cursor" : "Click in the script first to insert it");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddText(at, h.insert.back() == '(' ? ui.color.code_helper : ui.color.text, h.label.c_str());
        dl->AddText(ImVec2(at.x + name_w + gap, at.y), ui.color.text_dim, h.text.c_str());
        ImGui::PopID();
        if (clicked && _has_cursor) _insert_help(h);
    }
    ImGui::EndPopup();
}

void ScriptEditorPanel::_close_popup()
{
    _items.clear();
    _choice = 0;
    _hovered_item = -1;
    _moved = false;
    _over_popup = false;
}

void ScriptEditorPanel::_accept(int p_item)
{
    if (p_item < 0 || p_item >= (int)_items.size()) return;
    _insert = _items[p_item].name;
    if (_items[p_item].function && (_cursor >= (int)_seen.size() || _seen[_cursor] != '(')) _insert += "(";
    _close_popup();
}

void ScriptEditorPanel::_update_suggestions(const std::string& p_code, bool p_active)
{
    if (!p_active) {
        _close_popup();
        _typing = false;
        _edited = false;
        _toggle_comment = false;
        _held.clear();
        return;
    }
    if (!_edited) return;
    _edited = false;
    const bool open = !_items.empty();
    _close_popup();
    _typing = _change == 1 || _change == -1;
    if (_change == 1 || (_change == -1 && open)) _prefix = language.complete(p_code, (uint32_t)_cursor, _items);
}

ImU32 ScriptEditorPanel::_color(ScriptTokenKind p_kind)
{
    const UiStyle& ui = ui_style();
    switch (p_kind) {
        case ScriptTokenKind::KEYWORD: return ui.color.code_keyword;
        case ScriptTokenKind::TYPE: return ui.color.code_type;
        case ScriptTokenKind::NUMBER: return ui.color.code_number;
        case ScriptTokenKind::COMMENT: return ui.color.code_comment;
        case ScriptTokenKind::PREPROCESSOR: return ui.color.code_preprocessor;
        case ScriptTokenKind::HELPER: return ui.color.code_helper;
        case ScriptTokenKind::BUILTIN: return ui.color.code_builtin;
        default: return ui.color.text;
    }
}

ImVec2 ScriptEditorPanel::_position(const std::string& p_code, uint32_t p_at, ImVec2 p_origin)
{
    const uint32_t at = ImMin(p_at, (uint32_t)p_code.size());
    const size_t newline = at ? p_code.rfind('\n', at - 1) : std::string::npos;
    const size_t start = newline == std::string::npos ? 0 : newline + 1;
    const int line = (int)std::count(p_code.begin(), p_code.begin() + (ptrdiff_t)start, '\n');
    return ImVec2(p_origin.x + ImGui::CalcTextSize(p_code.data() + start, p_code.data() + at).x, p_origin.y + ImGui::GetFontSize() * (float)line);
}

void ScriptEditorPanel::_draw_code(const std::string& p_code, const Messages* p_messages, ImVec2 p_min, ImVec2 p_max, ImVec2 p_origin, ImDrawList* dl, bool p_hovered)
{
    const UiStyle& ui = ui_style();
    const float line_h = ImGui::GetFontSize();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const char* tooltip = nullptr;
    dl->PushClipRect(p_min, p_max, true);
    size_t token = 0;
    size_t start = 0;
    float y = p_origin.y;
    for (uint32_t line = 1; start <= p_code.size() && y < p_max.y; line++, y += line_h) {
        const size_t end = ImMin(p_code.find('\n', start), p_code.size());
        while (token < language.tokens.size() && language.tokens[token].end <= start) token++;
        if (y + line_h > p_min.y) {
            for (size_t t = token; t < language.tokens.size() && language.tokens[t].begin < end; t++) {
                const size_t a = ImMax((size_t)language.tokens[t].begin, start);
                const size_t b = ImMin((size_t)language.tokens[t].end, end);
                if (a >= b) continue;
                const float x = p_origin.x + ImGui::CalcTextSize(p_code.data() + start, p_code.data() + a).x;
                dl->AddText(ImVec2(x, y), _color(language.tokens[t].kind), p_code.data() + a, p_code.data() + b);
            }
            if (p_messages) {
                for (const ParticleScriptCompiler::Message& m : *p_messages) {
                    if (m.line != line) continue;
                    size_t a = start;
                    while (a < end && p_code[a] == ' ') a++;
                    size_t b = end;
                    const size_t quote = m.text.size() > 1 && m.text[0] == '\'' ? m.text.find('\'', 1) : std::string::npos;
                    if (quote != std::string::npos && quote > 1) {
                        const std::string word = m.text.substr(1, quote - 1);
                        const size_t found = p_code.find(word, start);
                        if (found != std::string::npos && found + word.size() <= end) {
                            a = found;
                            b = found + word.size();
                        }
                    }
                    const float x0 = p_origin.x + ImGui::CalcTextSize(p_code.data() + start, p_code.data() + a).x;
                    const float x1 = ImMax(x0 + line_h * 0.5f, p_origin.x + ImGui::CalcTextSize(p_code.data() + start, p_code.data() + b).x);
                    const float wave = ImFloor(line_h * 0.15f);
                    const float base = y + line_h - 1.0f;
                    int step = 0;
                    for (float x = x0; x < x1; x += wave, step++) dl->PathLineTo(ImVec2(x, base - (step & 1 ? wave : 0.0f)));
                    dl->PathStroke(m.warning ? ui.color.warning : ui.color.danger, ImDrawFlags_None, 1.0f);
                    if (p_hovered && mouse.y >= y && mouse.y < y + line_h && mouse.x >= x0 && mouse.x < x1 && !tooltip) tooltip = m.text.c_str();
                }
            }
        }
        start = end + 1;
    }
    dl->PopClipRect();
    if (tooltip && _items.empty()) ImGui::SetTooltip("%s", tooltip);
}

static constexpr ImGuiWindowFlags POPUP_FLAGS = ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar
    | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;

void ScriptEditorPanel::_draw_completions(const std::string& p_code, ImVec2 p_origin)
{
    _completions_above = false;
    if (_items.empty()) return;
    const UiStyle& ui = ui_style();
    const float line_h = ImGui::GetFontSize();
    const float row = ImFloor(line_h + ui.space.xs * 2.0f);
    const ImVec2 pad(ui.space.md, ui.space.xs);
    float name_w = 0.0f;
    float detail_w = 0.0f;
    for (const ScriptSymbol& s : _items) {
        name_w = ImMax(name_w, ImGui::CalcTextSize(s.name.c_str()).x);
        detail_w = ImMax(detail_w, ImGui::CalcTextSize(s.detail.c_str()).x);
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 size(ImMin(name_w + detail_w + line_h * 2.0f + pad.x * 2.0f, vp->WorkSize.x * 0.5f), row * (float)ImMin((int)_items.size(), POPUP_ROWS) + pad.y * 2.0f);
    const ImVec2 at = _position(p_code, (uint32_t)_cursor - ImMin(_prefix, (uint32_t)_cursor), p_origin);
    _completions_above = at.y + line_h + size.y > vp->WorkPos.y + vp->WorkSize.y;
    const float x = ImMax(vp->WorkPos.x, ImMin(at.x - pad.x, vp->WorkPos.x + vp->WorkSize.x - size.x));
    ImGui::SetNextWindowPos(ImVec2(x, _completions_above ? at.y - size.y : at.y + line_h));
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##script_completions", nullptr, POPUP_FLAGS);
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (_moved && _hovered_item < 0) {
        const float top = row * (float)_choice;
        const float view = size.y - pad.y * 2.0f;
        if (top < window->Scroll.y) ImGui::SetScrollY(top);
        else if (top + row > window->Scroll.y + view) ImGui::SetScrollY(top + row - view);
    } else if (!_moved && window->Appearing) {
        ImGui::SetScrollY(0.0f);
    }
    _over_popup = GImGui->HoveredWindow == window;
    _hovered_item = -1;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < (int)_items.size(); i++) {
        const ScriptSymbol& s = _items[i];
        const ImVec2 a(window->Pos.x + 1.0f, origin.y + row * (float)i);
        const ImVec2 b(window->Pos.x + size.x - 1.0f, a.y + row);
        const bool hovered = _over_popup && mouse.y >= a.y && mouse.y < b.y;
        if (hovered) _hovered_item = i;
        if (i == _choice) dl->AddRectFilled(a, b, ui.color.selection);
        else if (hovered) dl->AddRectFilled(a, b, ui.color.list_hover);
        const float y = ImFloor(a.y + ui.space.xs);
        dl->AddText(ImVec2(origin.x, y), _color(s.kind), s.name.c_str());
        dl->AddText(ImVec2(ImFloor(origin.x + name_w + line_h * 2.0f), y), ui.color.text_dim, s.detail.c_str());
    }
    ImGui::Dummy(ImVec2(1.0f, row * (float)_items.size()));
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void ScriptEditorPanel::_draw_call(const std::string& p_code, ImVec2 p_origin)
{
    if (!_typing) return;
    const ScriptCall call = language.call_at(p_code, (uint32_t)_cursor);
    if (!call.symbol) return;
    const UiStyle& ui = ui_style();
    const std::string& text = call.symbol->detail;
    size_t begin = text.find('(') + 1;
    for (uint32_t i = 0; i < call.parameter; i++) {
        const size_t comma = text.find(',', begin);
        if (comma == std::string::npos) {
            begin = text.size();
            break;
        }
        begin = comma + 1;
        while (begin < text.size() && text[begin] == ' ') begin++;
    }
    const size_t end = begin < text.size() ? ImMin(text.find_first_of(",)", begin), text.size()) : begin;

    const float line_h = ImGui::GetFontSize();
    const ImVec2 pad(ui.space.md, ui.space.xs);
    const ImVec2 size(ImGui::CalcTextSize(text.c_str()).x + pad.x * 2.0f, line_h + pad.y * 2.0f);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 at = _position(p_code, call.begin, p_origin);
    const ImVec2 cursor = _position(p_code, (uint32_t)_cursor, p_origin);
    const bool below = _completions_above || at.y - size.y < vp->WorkPos.y;
    const float x = ImMax(vp->WorkPos.x, ImMin(at.x - pad.x, vp->WorkPos.x + vp->WorkSize.x - size.x));
    ImGui::SetNextWindowPos(ImVec2(x, below ? cursor.y + line_h : at.y - size.y));
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::Begin("##script_call", nullptr, POPUP_FLAGS | ImGuiWindowFlags_NoInputs);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const char* s = text.c_str();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(p, ui.color.text_dim, s, s + begin);
    dl->AddText(ImVec2(p.x + ImGui::CalcTextSize(s, s + begin).x, p.y), ui.color.text_hi, s + begin, s + end);
    dl->AddText(ImVec2(p.x + ImGui::CalcTextSize(s, s + end).x, p.y), ui.color.text_dim, s + end);
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void ScriptEditorPanel::_draw_lines(const std::string& p_code, const Messages* p_messages, ImVec2 p_min, ImVec2 p_max, float p_text_y)
{
    const UiStyle& ui = ui_style();
    const float line_h = ImGui::GetFontSize();
    const int count = 1 + (int)std::count(p_code.begin(), p_code.end(), '\n');
    const int first = ImMax(0, (int)((p_min.y - p_text_y) / line_h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p_min, p_max, true);
    for (int i = first; i < count; i++) {
        const float y = p_text_y + line_h * (float)i;
        if (y > p_max.y) break;
        ImU32 color = ui.color.text_dim;
        if (p_messages) {
            for (const ParticleScriptCompiler::Message& m : *p_messages) {
                if (m.line != (uint32_t)i + 1) continue;
                color = m.warning ? ui.color.warning : ui.color.danger;
                if (!m.warning) break;
            }
        }
        char label[16];
        std::snprintf(label, sizeof(label), "%d", i + 1);
        dl->AddText(ImVec2(p_max.x - ui.space.xl - ImGui::CalcTextSize(label).x, y), color, label);
    }
    dl->PopClipRect();
}

void ScriptEditorPanel::_draw_text(ParticleDocument& r_document, const Messages* p_messages, ImVec2 p_size)
{
    const UiStyle& ui = ui_style();
    ImGuiIO& io = ImGui::GetIO();
    std::string& code = r_document.asset.code;
    language.load(APP_SHADER_DIR);
    ImGui::PushFont(ui.font.mono, 0.0f);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float gutter = ImFloor(ImGui::CalcTextSize("0000").x + ui.space.xl * 2.0f);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + gutter, origin.y));
    const ImGuiID id = ImGui::GetID("##code");
    const bool was_active = ImGui::GetActiveID() == id;
    if (code != _seen) {
        _length = code.size();
        _close_popup();
        _insert.clear();
        _held.clear();
        _has_cursor = false;
        _refocus = false;
        language.analyze(code);
        _seen = code;
        if (ImGuiInputTextState* state = ImGui::GetInputTextState(id)) state->ReloadUserBufAndKeepSelection();
    }

    std::vector<ImGuiKey> hidden;
    bool hide_mouse = false;
    if (was_active && !_items.empty()) {
        hidden = { ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_Tab, ImGuiKey_Escape };
        const bool whole_word = !_moved && !_items[0].function && _items[0].name.size() == _prefix;
        if (!whole_word) hidden.insert(hidden.end(), { ImGuiKey_Enter, ImGuiKey_KeypadEnter });
        const int count = (int)_items.size();
        const int step = (ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : 0) - (ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : 0);
        if (step) {
            _choice = (_choice + step + count) % count;
            _moved = true;
            _hovered_item = -1;
        }
        const bool enter = !whole_word && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
        if (_over_popup && io.MouseClicked[0]) {
            _popup_press = true;
            _accept(_hovered_item);
        } else if (enter || ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
            _accept(_choice);
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            _close_popup();
            _typing = false;
        }
    }
    if (was_active && io.KeyCtrl && !io.KeyAlt && (ImGui::IsKeyPressed(ImGuiKey_Slash, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadDivide, false))) _toggle_comment = true;
    if (!io.MouseDown[0]) _popup_press = false;
    hide_mouse = _popup_press;
    if (was_active) ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("##escape"), ImGuiInputFlags_LockThisFrame);

    std::vector<ImGuiKeyData> keys;
    for (const ImGuiKey key : hidden) {
        ImGuiKeyData* data = ImGui::GetKeyData(key);
        keys.push_back(*data);
        data->Down = false;
        data->DownDuration = -1.0f;
        data->DownDurationPrev = -1.0f;
    }
    const bool mouse_clicked = io.MouseClicked[0];
    const bool mouse_down = io.MouseDown[0];
    if (hide_mouse) io.MouseClicked[0] = io.MouseDown[0] = false;

    if (_refocus && !was_active) ImGui::SetKeyboardFocusHere();
    _code = &code;
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackEdit | ImGuiInputTextFlags_CallbackAlways;
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, ui.color.text_hi);
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_BLACK_TRANS);
    ImGui::InputTextMultiline("##code", code.data(), code.capacity() + 1, ImVec2(ImMax(1.0f, p_size.x - gutter), p_size.y), flags, _on_text, this);
    ImGui::PopStyleColor(2);
    _code = nullptr;

    for (size_t i = 0; i < hidden.size(); i++) *ImGui::GetKeyData(hidden[i]) = keys[i];
    if (hide_mouse) {
        io.MouseClicked[0] = mouse_clicked;
        io.MouseDown[0] = mouse_down;
    }

    if (code != _seen) {
        language.analyze(code);
        _seen = code;
    }
    const bool active = ImGui::GetActiveID() == id;
    _update_suggestions(code, active);

    char child[256];
    std::snprintf(child, sizeof(child), "%s/%s_%08X", ImGui::GetCurrentWindow()->Name, "##code", id);
    if (ImGuiWindow* text = ImGui::FindWindowByName(child)) {
        const ImGuiInputTextState* state = ImGui::GetInputTextState(id);
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        const ImVec2 start(ImTrunc(text->Pos.x + padding.x - (state && active ? state->Scroll.x : 0.0f)), ImTrunc(text->Pos.y + padding.y - text->Scroll.y));
        _draw_lines(code, p_messages, origin, ImVec2(origin.x + gutter, origin.y + p_size.y), start.y);
        _draw_code(code, p_messages, text->InnerRect.Min, text->InnerRect.Max, start, text->DrawList, GImGui->HoveredWindow == text);
        if (active) {
            _draw_completions(code, start);
            _draw_call(code, start);
        }
    }
    ImGui::PopFont();
}

void ScriptEditorPanel::_draw_errors(const Messages& p_messages, float p_height)
{
    const UiStyle& ui = ui_style();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui.space.xl, ui.space.md));
    ImGui::BeginChild("##errors", ImVec2(0.0f, p_height), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    for (const ParticleScriptCompiler::Message& m : p_messages) {
        ImGui::PushStyleColor(ImGuiCol_Text, m.warning ? ui.color.warning : ui.color.danger);
        if (m.line) ImGui::TextWrapped("Line %u: %s", m.line, m.text.c_str());
        else ImGui::TextWrapped("%s", m.text.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
}

void ScriptEditorPanel::_draw_empty(ParticleDocument* p_document)
{
    const UiStyle& ui = ui_style();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 middle(p.x + avail.x, p.y + avail.y * (p_document ? 0.7f : 1.0f));
    ui_text_centered(ImGui::GetWindowDrawList(), p, middle, ui.color.text_dim, p_document ? "This particle uses the built-in leaf motion" : "Open a particle to edit its script");
    if (!p_document) return;
    const char* label = ICON_FA_PLUS "  Add Script";
    const float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 4.0f;
    ImGui::SetCursorScreenPos(ImVec2(ImFloor(p.x + (avail.x - width) * 0.5f), ImFloor(p.y + avail.y * 0.35f + ImGui::GetFrameHeight())));
    if (ImGui::Button(label, ImVec2(width, 0.0f))) add_script(*p_document);
}

void ScriptEditorPanel::draw_contents(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    ParticleDocument* p = particle(ctx);
    if (!p) {
        _draw_empty(nullptr);
        return;
    }

    ImGui::PushID((int)(p->guid.value ^ (p->guid.value >> 32)));
    if (p->asset.code.empty() && ImGui::GetActiveID() != ImGui::GetID("##code")) {
        _draw_empty(p);
        ImGui::PopID();
        return;
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (ctx.particle_scripts && ImGui::GetTime() - _edit_time > CHECK_DELAY_S) ctx.particle_scripts->check(ctx, p->guid, p->asset.code);
    const Messages* errors = ctx.particle_scripts ? ctx.particle_scripts->messages(p->guid) : nullptr;
    const size_t rows = errors ? std::min(errors->size(), ERROR_ROWS) : 0;
    const float errors_h = rows ? ImMin(ImFloor(ImGui::GetTextLineHeightWithSpacing() * (float)rows + ui.space.md * 2.0f), ImFloor(avail.y * 0.5f)) : 0.0f;
    _draw_text(*p, errors, ImVec2(avail.x, ImMax(1.0f, avail.y - errors_h)));
    if (rows) {
        ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + avail.y - errors_h));
        _draw_errors(*errors, errors_h);
    }
    ImGui::PopID();
}

}
