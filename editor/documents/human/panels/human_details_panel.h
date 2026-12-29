#pragma once
#include <editor/layout/panel.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct HumanDocument;

struct HumanDetailsPanel : Panel
{
    HumanDocument* tab = nullptr;

    const char* name() const override { return ICON_FA_USER "  Human"; }

    void _draw_human();
    void _draw_body();
    void _draw_eyes(EditorContext& ctx);
    bool _draw_eye_presets(EditorContext& ctx);
    bool _draw_iris_patterns(EditorContext& ctx);
    bool _draw_eye_values(EditorContext& ctx);
    void draw_contents(EditorContext& ctx) override;
};

}
