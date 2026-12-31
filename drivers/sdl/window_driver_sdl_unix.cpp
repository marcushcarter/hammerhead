#include <drivers/sdl/window_driver_sdl.h>
#include <cstring>

namespace hh::drivers {

static SDL_Surface* _load_png(const void* p_png, size_t p_size)
{
    SDL_IOStream* stream = SDL_IOFromConstMem(p_png, p_size);
    return stream ? SDL_LoadPNG_IO(stream, true) : nullptr;
}

/****************/
/**** WINDOW ****/
/****************/

void WindowDriverSDL::window_set_cloaked(Window& r_window, bool p_cloaked)
{
    if (r_window.handle) run_on_main([&] { SDL_SetWindowOpacity(r_window.handle, p_cloaked ? 0.0f : 1.0f); });
}

Error WindowDriverSDL::window_set_app_icon(Window& r_window, const void* p_png, size_t p_size)
{
    using enum Error;
    ERR_FAIL_COND_V(!r_window.handle || !p_png, FAILED);
    SDL_Surface* icon = _load_png(p_png, p_size);
    ERR_FAIL_COND_V_MSG(!icon, FAILED, "Couldn't decode the window icon.");
    SDL_SetWindowIcon(r_window.handle, icon);
    SDL_DestroySurface(icon);
    return OK;
}

Error WindowDriverSDL::window_set_icon_file(Window& r_window, const std::filesystem::path& p_path)
{
    using enum Error;
    static constexpr size_t HEADER_SIZE = 6;
    static constexpr size_t ENTRY_SIZE = 16;
    ERR_FAIL_COND_V(!r_window.handle, FAILED);

    size_t size = 0;
    uint8_t* file = static_cast<uint8_t*>(SDL_LoadFile(p_path.string().c_str(), &size));
    if (!file) return FAILED;

    SDL_Surface* icon = nullptr;
    uint16_t count = 0;
    if (size >= HEADER_SIZE) std::memcpy(&count, file + 4, sizeof(count));
    for (size_t i = 0; i < count && HEADER_SIZE + (i + 1) * ENTRY_SIZE <= size; i++) {
        uint32_t length = 0;
        uint32_t offset = 0;
        std::memcpy(&length, file + HEADER_SIZE + i * ENTRY_SIZE + 8, sizeof(length));
        std::memcpy(&offset, file + HEADER_SIZE + i * ENTRY_SIZE + 12, sizeof(offset));
        if ((uint64_t)offset + length > size) continue;
        SDL_Surface* image = _load_png(file + offset, length);
        if (!image) continue;
        if (icon && icon->w >= image->w) {
            SDL_DestroySurface(image);
            continue;
        }
        if (icon) SDL_DestroySurface(icon);
        icon = image;
    }
    SDL_free(file);
    if (!icon) return FAILED;
    SDL_SetWindowIcon(r_window.handle, icon);
    SDL_DestroySurface(icon);
    return OK;
}

Error WindowDriverSDL::window_set_titlebar_color(Window& r_window, uint32_t p_color)
{
    using enum Error;
    (void)p_color;
    return r_window.handle ? OK : FAILED;
}

/****************/
/**** NOTIFY ****/
/****************/

void WindowDriverSDL::notify(Window& r_window, const std::string& p_title, const std::string& p_message)
{
    if (!r_window.handle) return;
#if defined(SDL_PLATFORM_MACOS)
    const char* args[] = {
        "osascript",
        "-e", "on run argv",
        "-e", "display notification (item 2 of argv) with title (item 1 of argv)",
        "-e", "end run",
        "--", p_title.c_str(), p_message.c_str(), nullptr
    };
#else
    const char* args[] = { "notify-send", "--app-name=Hammerhead", "--", p_title.c_str(), p_message.c_str(), nullptr };
#endif
    SDL_Process* process = SDL_CreateProcess(args, false);
    if (process) SDL_DestroyProcess(process);
}

/****************/
/**** SYSTEM ****/
/****************/

bool WindowDriverSDL::shift_held()
{
    return (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
}

/******************/
/**** PLATFORM ****/
/******************/

void WindowDriverSDL::_platform_window_created(Window& r_window) { (void)r_window; }
void WindowDriverSDL::_platform_window_free(Window& r_window) { (void)r_window; }
void WindowDriverSDL::_platform_frame_changed(Window& r_window) { (void)r_window; }
void WindowDriverSDL::_platform_loading_changed(Window& r_window) { (void)r_window; }
bool WindowDriverSDL::_platform_is_cloaked(const Window& p_window) { (void)p_window; return false; }

}
