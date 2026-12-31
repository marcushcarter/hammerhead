#pragma once
#include <core/base/vsync_mode.h>
#include <core/base/error.h>
#include <core/settings/user_settings.h>
#include <imgui.h>

namespace hh {

namespace drivers { struct WindowDriverSDL; }

struct Theme
{
    void apply() const;

    static uint32_t to_colorref(const ImVec4& p_color);
};

struct EditorSettings
{
    Theme theme;
    int fps_cap = 120;
    bool reopen_last_project = true;
    bool dirty = false;
};

UserSettings& editor_game_settings();

}
