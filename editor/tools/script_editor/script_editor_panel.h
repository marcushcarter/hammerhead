#pragma once
#include <editor/layout/panel.h>
#include <editor/tools/script_editor/particle_script_compiler.h>
#include <IconsFontAwesome6.h>
#include <string>
#include <vector>

struct ImGuiInputTextCallbackData;

namespace hh {

struct ParticleDocument;

struct ScriptEditorPanel : Panel
{
    static constexpr size_t ERROR_ROWS = 5;

    std::string* _code = nullptr;
    std::string _seen;
    size_t _length = 0;
    int _drawn_frame = -10;
    bool _focused = false;

    static ParticleDocument* particle(EditorContext& ctx);
    static void add_script(ParticleDocument& r_document);
    bool takes_save(EditorContext& ctx) const;

    static int _on_text(ImGuiInputTextCallbackData* p_data);
    void _draw_text(ParticleDocument& r_document, const std::vector<ParticleScriptCompiler::Message>* p_errors, ImVec2 p_size);
    void _draw_lines(const std::string& p_code, const std::vector<ParticleScriptCompiler::Message>* p_errors, ImVec2 p_min, ImVec2 p_max, float p_text_y);
    void _draw_errors(const std::vector<ParticleScriptCompiler::Message>& p_errors, float p_height);
    void _draw_empty(ParticleDocument* p_document);

    const char* name() const override { return "Script Editor"; }
    const char* icon() const override { return ICON_FA_CODE; }
    ImVec2 window_padding() const override { return ImVec2(0.0f, 0.0f); }
    ImGuiWindowFlags window_flags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }
    void draw_header(EditorContext& ctx, ToolbarRow& r_row) override;
    void draw_contents(EditorContext& ctx) override;
};

}
