#pragma once
#include <editor/layout/panel.h>
#include <IconsFontAwesome6.h>

namespace hh {

struct HumanDocument;

struct HumanDetailsPanel : Panel
{
    HumanDocument* tab = nullptr;

    const char* name() const override { return ICON_FA_USER "  Human"; }

    void draw_contents(EditorContext& ctx) override;
};

}
