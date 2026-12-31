#include <drivers/sdl/dialogs_sdl.h>
#include <drivers/sdl/window_driver_sdl.h>
#include <core/base/error.h>
#include <SDL3/SDL.h>
#include <atomic>
#include <string>

namespace hh::drivers {

static constexpr Uint32 WAIT_MS = 8;

struct FileResult
{
    std::atomic<bool> done = false;
    std::vector<std::filesystem::path> paths;
    std::string error;
};

static void SDLCALL _on_files(void* p_data, const char* const* p_files, int p_filter)
{
    (void)p_filter;
    FileResult& result = *static_cast<FileResult*>(p_data);
    if (!p_files) result.error = SDL_GetError();
    for (const char* const* file = p_files; file && *file; file++) result.paths.emplace_back(reinterpret_cast<const char8_t*>(*file));
    result.done = true;
}

static std::vector<std::filesystem::path> _show_files(SDL_FileDialogType p_type, const std::vector<SDLDialogs::Filter>& p_filters, const wchar_t* p_title, const char* p_accept, bool p_many)
{
    std::vector<SDL_DialogFileFilter> filters;
    for (const SDLDialogs::Filter& f : p_filters) filters.push_back({ f.name, f.extensions });

    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, SDL_GetKeyboardFocus());
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, filters.empty() ? nullptr : filters.data());
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, (Sint64)filters.size());
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, p_many);
    if (p_title) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, WindowDriverSDL::wide_to_utf8(p_title).c_str());
    if (p_accept) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_ACCEPT_STRING, p_accept);

    FileResult result;
    SDL_ShowFileDialogWithProperties(p_type, _on_files, &result, props);
    while (!result.done) {
        SDL_PumpEvents();
        SDL_Delay(WAIT_MS);
    }
    SDL_DestroyProperties(props);
    if (!result.error.empty()) log_write("Dialogs: %s", result.error.c_str());
    return std::move(result.paths);
}

static int _show_message(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body, const std::vector<SDL_MessageBoxButtonData>& p_buttons, int p_fallback)
{
    const std::string title = WindowDriverSDL::wide_to_utf8(p_title);
    const std::string message = WindowDriverSDL::wide_to_utf8(p_heading) + "\n\n" + WindowDriverSDL::wide_to_utf8(p_body);

    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_WARNING | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    data.window = SDL_GetKeyboardFocus();
    data.title = title.c_str();
    data.message = message.c_str();
    data.numbuttons = (int)p_buttons.size();
    data.buttons = p_buttons.data();

    int button = p_fallback;
    if (!SDL_ShowMessageBox(&data, &button)) {
        log_write("Dialogs: %s", SDL_GetError());
        return p_fallback;
    }
    return button < 0 ? p_fallback : button;
}

/***************/
/**** FILES ****/
/***************/

std::filesystem::path SDLDialogs::save_file(const std::vector<Filter>& p_filters)
{
    const std::vector<std::filesystem::path> paths = _show_files(SDL_FILEDIALOG_SAVEFILE, p_filters, nullptr, nullptr, false);
    return paths.empty() ? std::filesystem::path{} : paths.front();
}

std::filesystem::path SDLDialogs::open_file(const std::vector<Filter>& p_filters)
{
    const std::vector<std::filesystem::path> paths = _show_files(SDL_FILEDIALOG_OPENFILE, p_filters, nullptr, nullptr, false);
    return paths.empty() ? std::filesystem::path{} : paths.front();
}

std::vector<std::filesystem::path> SDLDialogs::open_files(const std::vector<Filter>& p_filters)
{
    return _show_files(SDL_FILEDIALOG_OPENFILE, p_filters, nullptr, nullptr, true);
}

std::filesystem::path SDLDialogs::open_folder(const wchar_t* p_title)
{
    const std::vector<std::filesystem::path> paths = _show_files(SDL_FILEDIALOG_OPENFOLDER, {}, p_title, "Select Folder", false);
    return paths.empty() ? std::filesystem::path{} : paths.front();
}

/******************/
/**** MESSAGES ****/
/******************/

void SDLDialogs::warning(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body)
{
    _show_message(p_title, p_heading, p_body, { { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "OK" } }, 0);
}

bool SDLDialogs::confirm(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body)
{
    constexpr int CANCEL = 0;
    constexpr int ACCEPT = 1;
    return _show_message(p_title, p_heading, p_body, {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, ACCEPT, "OK" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, CANCEL, "Cancel" },
    }, CANCEL) == ACCEPT;
}

bool SDLDialogs::ask(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body, const wchar_t* p_accept, const wchar_t* p_decline)
{
    constexpr int DECLINE = 0;
    constexpr int ACCEPT = 1;
    const std::string accept = WindowDriverSDL::wide_to_utf8(p_accept);
    const std::string decline = WindowDriverSDL::wide_to_utf8(p_decline);
    return _show_message(p_title, p_heading, p_body, {
        { 0, ACCEPT, accept.c_str() },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, DECLINE, decline.c_str() },
    }, DECLINE) == ACCEPT;
}

SDLDialogs::SaveChoice SDLDialogs::ask_save(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body, const wchar_t* p_save)
{
    const std::string save = WindowDriverSDL::wide_to_utf8(p_save);
    return (SaveChoice)_show_message(p_title, p_heading, p_body, {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, (int)SaveChoice::SAVE, save.c_str() },
        { 0, (int)SaveChoice::DISCARD, "Continue Without Saving" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, (int)SaveChoice::CANCEL, "Cancel" },
    }, (int)SaveChoice::CANCEL);
}

}
