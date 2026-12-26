#pragma once
#include <editor/application/editor_context.h>

namespace hh {

struct ToolStrip;
struct PropertiesPanel;

struct EditorMode
{
    virtual ~EditorMode() = default;
    virtual const char* name() const = 0;
    virtual const char* icon() const = 0;
    virtual void draw_tools(EditorContext& ctx, ToolStrip& r_strip) = 0;
    virtual void draw_properties(EditorContext& ctx, PropertiesPanel& r_panel) = 0;
};

}
