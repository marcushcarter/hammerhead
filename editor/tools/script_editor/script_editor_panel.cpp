#include <editor/tools/script_editor/script_editor_panel.h>
#include <editor/assets/resource_viewer_panel.h>
#include <editor/documents/particle/particle_document.h>
#include <editor/ui/toolbar_row.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cstdio>

namespace hh {

ParticleDocument* ScriptEditorPanel::particle(EditorContext& ctx)
{
    return ctx.resource_viewer ? ctx.resource_viewer->particle() : nullptr;
}

void ScriptEditorPanel::add_script(ParticleDocument& r_document)
{
    if (r_document.asset.code.empty()) r_document.asset.code = ParticleProgram::default_code();
}

bool ScriptEditorPanel::takes_save(EditorContext& ctx) const
{
    return _focused && ImGui::GetFrameCount() - _drawn_frame <= 1 && particle(ctx);
}

void ScriptEditorPanel::draw_header(EditorContext& ctx, ToolbarRow& r_row)
{
    ParticleDocument* p = particle(ctx);
    if (!p) return;
    r_row.save(ctx, *p);
    r_row.text((p->path.stem().string() + (p->dirty() ? "*" : "")).c_str());
    r_row.gap();
    if (ctx.particle_scripts) r_row.text(ctx.particle_scripts->status(ctx, p->guid, p->asset.code));
}

int ScriptEditorPanel::_on_text(ImGuiInputTextCallbackData* p_data)
{
    ScriptEditorPanel& panel = *static_cast<ScriptEditorPanel*>(p_data->UserData);
    if (p_data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        panel._code->resize((size_t)p_data->BufTextLen);
        p_data->Buf = panel._code->data();
        return 0;
    }

    const int cursor = p_data->CursorPos;
    const bool typed = (size_t)p_data->BufTextLen == panel._length + 1 && cursor > 0;
    if (typed && p_data->Buf[cursor - 1] == '\t' && ImGui::IsKeyPressed(ImGuiKey_Tab)) {
        p_data->DeleteChars(cursor - 1, 1);
        p_data->InsertChars(cursor - 1, "    ");
    } else if (typed && p_data->Buf[cursor - 1] == '\n' && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
        int start = cursor - 1;
        while (start > 0 && p_data->Buf[start - 1] != '\n') start--;
        int end = start;
        while (end < cursor - 1 && p_data->Buf[end] == ' ') end++;
        std::string indent((size_t)(end - start), ' ');
        if (cursor > 1 && p_data->Buf[cursor - 2] == '{') indent += "    ";
        if (!indent.empty()) p_data->InsertChars(cursor, indent.c_str());
    }
    panel._length = (size_t)p_data->BufTextLen;
    return 0;
}

void ScriptEditorPanel::_draw_lines(const std::string& p_code, const std::vector<ParticleScriptCompiler::Message>* p_errors, ImVec2 p_min, ImVec2 p_max, float p_text_y)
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
        const bool bad = p_errors && std::any_of(p_errors->begin(), p_errors->end(), [&](const auto& e) { return e.line == (uint32_t)i + 1; });
        char label[16];
        std::snprintf(label, sizeof(label), "%d", i + 1);
        dl->AddText(ImVec2(p_max.x - ui.space.xl - ImGui::CalcTextSize(label).x, y), bad ? ui.color.danger : ui.color.text_dim, label);
    }
    dl->PopClipRect();
}

void ScriptEditorPanel::_draw_text(ParticleDocument& r_document, const std::vector<ParticleScriptCompiler::Message>* p_errors, ImVec2 p_size)
{
    const UiStyle& ui = ui_style();
    std::string& code = r_document.asset.code;
    ImGui::PushFont(ui.font.mono, 0.0f);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float gutter = ImFloor(ImGui::CalcTextSize("0000").x + ui.space.xl * 2.0f);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + gutter, origin.y));
    const ImGuiID id = ImGui::GetID("##code");
    if (ImGui::GetActiveID() == id) ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("##escape"), ImGuiInputFlags_LockThisFrame);
    if (code != _seen) {
        _length = code.size();
        if (ImGuiInputTextState* state = ImGui::GetInputTextState(id)) state->ReloadUserBufAndKeepSelection();
    }

    _code = &code;
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackEdit;
    ImGui::InputTextMultiline("##code", code.data(), code.capacity() + 1, ImVec2(ImMax(1.0f, p_size.x - gutter), p_size.y), flags, _on_text, this);
    _code = nullptr;
    _seen = code;

    char child[256];
    std::snprintf(child, sizeof(child), "%s/%s_%08X", ImGui::GetCurrentWindow()->Name, "##code", id);
    const ImGuiWindow* text = ImGui::FindWindowByName(child);
    _draw_lines(code, p_errors, origin, ImVec2(origin.x + gutter, origin.y + p_size.y), origin.y + ImGui::GetStyle().FramePadding.y - (text ? text->Scroll.y : 0.0f));
    ImGui::PopFont();
}

void ScriptEditorPanel::_draw_errors(const std::vector<ParticleScriptCompiler::Message>& p_errors, float p_height)
{
    const UiStyle& ui = ui_style();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui.space.xl, ui.space.md));
    ImGui::BeginChild("##errors", ImVec2(0.0f, p_height), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PushStyleColor(ImGuiCol_Text, ui.color.danger);
    for (const ParticleScriptCompiler::Message& e : p_errors) {
        if (e.line) ImGui::TextWrapped("Line %u: %s", e.line, e.text.c_str());
        else ImGui::TextWrapped("%s", e.text.c_str());
    }
    ImGui::PopStyleColor();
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
    _drawn_frame = ImGui::GetFrameCount();
    _focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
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
    const std::vector<ParticleScriptCompiler::Message>* errors = ctx.particle_scripts ? ctx.particle_scripts->errors(p->guid) : nullptr;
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
