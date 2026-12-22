#include <editor/viewport/viewport_windows.h>

namespace hh {

UserSettings& editor_game_settings()
{
    static UserSettings settings;
    return settings;
}

}
