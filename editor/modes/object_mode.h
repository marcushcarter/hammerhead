#pragma once
#include <editor/modes/editor_mode.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct ObjectMode : EditorMode
{
    const char* name() const override { return "Object"; }
    const char* icon() const override { return ICON_FA_CUBE; }
    void draw_tools(EditorContext& ctx, ToolStrip& r_strip) override;
    void draw_properties(EditorContext& ctx, PropertiesPanel& r_panel) override;
};

}
