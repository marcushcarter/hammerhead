#include <drivers/sdl/window_driver_sdl.h>
#include <drivers/sdl/cursor_lock_sdl.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <backends/imgui_impl_sdl3.h>
#include <algorithm>
#include <cmath>

namespace hh::drivers {

/***************/
/**** SETUP ****/
/***************/

std::wstring WindowDriverSDL::utf8_to_wide(std::string_view p_text)
{
    if (p_text.empty()) return {};
    const std::string text(p_text);
    char* converted = SDL_iconv_string("WCHAR_T", "UTF-8", text.c_str(), text.size() + 1);
    if (!converted) return {};
    std::wstring out = reinterpret_cast<const wchar_t*>(converted);
    SDL_free(converted);
    return out;
}

std::string WindowDriverSDL::wide_to_utf8(std::wstring_view p_text)
{
    if (p_text.empty()) return {};
    const std::wstring text(p_text);
    char* converted = SDL_iconv_string("UTF-8", "WCHAR_T", reinterpret_cast<const char*>(text.c_str()), (text.size() + 1) * sizeof(wchar_t));
    if (!converted) return {};
    std::string out = converted;
    SDL_free(converted);
    return out;
}

Error WindowDriverSDL::initialize()
{
    using enum Error;

    SDL_SetMainReady();
    SDL_SetAppMetadata("Hammerhead", nullptr, nullptr);
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    SDL_SetHint(SDL_HINT_MOUSE_EMULATE_WARP_WITH_RELATIVE, "0");
    SDL_SetHintWithPriority("SDL_BORDERLESS_WINDOWED_STYLE", "1", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority("SDL_BORDERLESS_RESIZABLE_STYLE", "1", SDL_HINT_OVERRIDE);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        log_write("SDL: %s", SDL_GetError());
        ERR_FAIL_COND_V_MSG(true, FAILED, "Couldn't initialize SDL.");
    }
    SDL_AddEventWatch(_moving_watch, this);
    return OK;
}

void WindowDriverSDL::shutdown()
{
    SDL_RemoveEventWatch(_moving_watch, this);
    if (grab_cursor) SDL_DestroyCursor(grab_cursor);
    grab_cursor = nullptr;
    grab_cursor_previous = nullptr;
    grab_cursor_scale = 0;
    SDL_Quit();
}

void WindowDriverSDL::poll_events()
{
    SDL_Event event;
    pumping = true;
    while (SDL_PollEvent(&event)) _process_event(event);
    pumping = false;
}

bool WindowDriverSDL::wait_events(uint32_t p_timeout_ms)
{
    pumping = true;
    const bool pending = SDL_WaitEventTimeout(nullptr, (Sint32)std::min(p_timeout_ms, (uint32_t)INT32_MAX));
    poll_events();
    return pending;
}

bool WindowDriverSDL::_moving_watch(void* p_data, SDL_Event* p_event)
{
    if (p_event->type != SDL_EVENT_WINDOW_EXPOSED || p_event->window.data1 != 1) return true;
    WindowDriverSDL& driver = *static_cast<WindowDriverSDL*>(p_data);
    if (!driver.pumping || !driver.on_window_moving) return true;

    SDL_Window* handle = SDL_GetWindowFromEvent(p_event);
    const auto found = std::find_if(driver.windows.begin(), driver.windows.end(), [&](const Window* p_w) { return p_w->handle == handle; });
    if (!handle || found == driver.windows.end()) return true;
    Window& window = **found;

    if (driver.window_is_maximized(window) != window.maximized) _window_update_size(window);
    int w = 0;
    int h = 0;
    if (!SDL_GetWindowSizeInPixels(handle, &w, &h) || (uint32_t)w != window.width || (uint32_t)h != window.height) return true;

    driver.pumping = false;
    driver.on_window_moving();
    driver.pumping = true;
    return true;
}

void WindowDriverSDL::_process_event(const SDL_Event& p_event)
{
    if (p_event.type == SDL_EVENT_QUIT) {
        for (Window* w : windows) w->close_requested = true;
        return;
    }

    SDL_Window* handle = SDL_GetWindowFromEvent(&p_event);
    const auto found = std::find_if(windows.begin(), windows.end(), [&](const Window* p_w) { return p_w->handle == handle; });
    if (!handle || found == windows.end()) return;
    Window& window = **found;

    switch (p_event.type) {
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
            if (window.loading) break;
            _window_update_size(window);
            window.resized = true;
            break;
        }

        case SDL_EVENT_WINDOW_EXPOSED: {
            if (window.loading && window.loading_paint) _loading_paint(window);
            break;
        }

        case SDL_EVENT_WINDOW_FOCUS_GAINED: {
            window.focus_gained = true;
            break;
        }

        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
            window.close_requested = true;
            return;
        }

        case SDL_EVENT_MOUSE_MOTION: {
            if (!SDL_GetWindowRelativeMouseMode(handle)) break;
            CursorLockSDL::on_motion(p_event.motion.xrel, p_event.motion.yrel);
            return;
        }

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (_caption_button_event(window, p_event)) return;
            break;
        }
    }

    if (window.imgui && !window.loading && ImGui::GetCurrentContext() && ImGui::GetIO().BackendPlatformUserData) ImGui_ImplSDL3_ProcessEvent(&p_event);
}

/****************/
/**** WINDOW ****/
/****************/

Error WindowDriverSDL::window_create(Window& r_window, const WindowCreateInfo& p_ci)
{
    using enum Error;
    ERR_FAIL_COND_V_MSG(r_window.handle != nullptr, FAILED, "Window already created.");

    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN;
    if (p_ci.resizable) flags |= SDL_WINDOW_RESIZABLE;
    if (p_ci.frame != Frame::SYSTEM) flags |= SDL_WINDOW_BORDERLESS;

    SDL_Window* handle = SDL_CreateWindow(p_ci.title.c_str(), p_ci.width, p_ci.height, flags);
    if (!handle) {
        log_write("SDL: %s", SDL_GetError());
        ERR_FAIL_COND_V_MSG(true, FAILED, "Couldn't create the window.");
    }
    if (p_ci.centered) SDL_SetWindowPosition(handle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

    r_window.handle = handle;
    r_window.close_requested = false;
    r_window.frame = p_ci.frame;
    r_window.resizable = p_ci.resizable;
    r_window.imgui = p_ci.imgui;
    windows.push_back(&r_window);

    _platform_window_created(r_window);
    if (p_ci.frame != Frame::SYSTEM) {
        SDL_SetWindowHitTest(handle, _hit_test, &r_window);
        _platform_frame_changed(r_window);
    }
    _window_update_size(r_window);
    if (p_ci.frame == Frame::CUSTOM) _window_layout_controls(r_window);
    return OK;
}

void WindowDriverSDL::window_free(Window& r_window)
{
    if (!r_window.handle) return;
    _platform_window_free(r_window);
    std::erase(windows, &r_window);
    SDL_DestroyWindow(r_window.handle);

    r_window.handle = nullptr;
    r_window.width = 0;
    r_window.height = 0;
    r_window.frame = Frame::SYSTEM;
    r_window.resizable = true;
    r_window.imgui = false;
    r_window.titlebar_height = 0;
    r_window.titlebar_interactive_rects.clear();
    r_window.ctrl_min = r_window.ctrl_max = r_window.ctrl_close = SDL_Rect{};
    r_window.has_ctrls = false;
    r_window.ctrl_pressed = CaptionButton::NONE;
    r_window.focus_gained = false;
    r_window.resized = false;
    r_window.fullscreen = Fullscreen::OFF;
    r_window.fullscreen_monitor = 0;
}

void WindowDriverSDL::_window_update_size(Window& r_window)
{
    int w = 0;
    int h = 0;
    if (!SDL_GetWindowSizeInPixels(r_window.handle, &w, &h)) return;
    r_window.width = (uint32_t)w;
    r_window.height = (uint32_t)h;
    r_window.maximized = (SDL_GetWindowFlags(r_window.handle) & SDL_WINDOW_MAXIMIZED) != 0;
    if (r_window.frame == Frame::CUSTOM && r_window.has_ctrls) _window_layout_controls(r_window);
}

void WindowDriverSDL::_window_layout_controls(Window& r_window)
{
    int width = 0;
    SDL_GetWindowSize(r_window.handle, &width, nullptr);
    const int bw = CAPTION_BUTTON_WIDTH;
    const int bh = CAPTION_BUTTON_HEIGHT;
    r_window.ctrl_min = { width - bw * 3, 0, bw, bh };
    r_window.ctrl_max = { width - bw * 2, 0, bw, bh };
    r_window.ctrl_close = { width - bw, 0, bw, bh };
    r_window.has_ctrls = true;
}

WindowDriverSDL::CaptionButton WindowDriverSDL::_caption_button_at(const Window& p_window, SDL_Point p_client)
{
    if (p_window.frame != Frame::CUSTOM || p_window.fullscreen != Fullscreen::OFF) return CaptionButton::NONE;
    if (p_window.loading) {
        int width = 0;
        SDL_GetWindowSize(p_window.handle, &width, nullptr);
        if (p_client.y < 0 || p_client.y >= LOADING_BUTTON_HEIGHT || p_client.x >= width) return CaptionButton::NONE;
        if (p_client.x >= width - LOADING_BUTTON_WIDTH) return CaptionButton::CLOSE;
        if (p_client.x >= width - LOADING_BUTTON_WIDTH * 2) return CaptionButton::MINIMIZE;
        return CaptionButton::NONE;
    }
    if (!p_window.has_ctrls) return CaptionButton::NONE;
    if (SDL_PointInRect(&p_client, &p_window.ctrl_close)) return CaptionButton::CLOSE;
    if (SDL_PointInRect(&p_client, &p_window.ctrl_max)) return CaptionButton::MAXIMIZE;
    if (SDL_PointInRect(&p_client, &p_window.ctrl_min)) return CaptionButton::MINIMIZE;
    return CaptionButton::NONE;
}

void WindowDriverSDL::_caption_button_press(Window& r_window, CaptionButton p_button)
{
    switch (p_button) {
        case CaptionButton::MINIMIZE: SDL_MinimizeWindow(r_window.handle); break;
        case CaptionButton::MAXIMIZE: window_toggle_maximize(r_window); break;
        case CaptionButton::CLOSE: r_window.close_requested = true; break;
        case CaptionButton::NONE: break;
    }
}

bool WindowDriverSDL::_caption_button_event(Window& r_window, const SDL_Event& p_event)
{
    if (p_event.button.button != SDL_BUTTON_LEFT) return false;
    const CaptionButton button = _caption_button_at(r_window, SDL_Point{ (int)std::floor(p_event.button.x), (int)std::floor(p_event.button.y) });
    if (p_event.button.down) {
        r_window.ctrl_pressed = button;
        return button != CaptionButton::NONE;
    }
    const CaptionButton pressed = r_window.ctrl_pressed;
    r_window.ctrl_pressed = CaptionButton::NONE;
    if (pressed == CaptionButton::NONE) return false;
    if (pressed == button) _caption_button_press(r_window, button);
    return true;
}

SDL_HitTestResult SDLCALL WindowDriverSDL::_hit_test(SDL_Window* p_handle, const SDL_Point* p_point, void* p_data)
{
    const Window& window = *static_cast<const Window*>(p_data);
    if (window.frame == Frame::SYSTEM || window.fullscreen != Fullscreen::OFF) return SDL_HITTEST_NORMAL;

    if (window.loading) {
        if (_caption_button_at(window, *p_point) != CaptionButton::NONE) return SDL_HITTEST_NORMAL;
        return p_point->y < LOADING_BUTTON_HEIGHT ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
    }

    if (window.resizable && !(SDL_GetWindowFlags(p_handle) & SDL_WINDOW_MAXIMIZED)) {
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(p_handle, &width, &height);
        const int border = (int)std::lround(RESIZE_BORDER * std::max(1.0f, SDL_GetWindowDisplayScale(p_handle)));
        const bool l = p_point->x < border;
        const bool r = p_point->x >= width - border;
        const bool t = p_point->y < border;
        const bool b = p_point->y >= height - border;
        if (t && l) return SDL_HITTEST_RESIZE_TOPLEFT;
        if (t && r) return SDL_HITTEST_RESIZE_TOPRIGHT;
        if (b && l) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
        if (b && r) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
        if (l) return SDL_HITTEST_RESIZE_LEFT;
        if (r) return SDL_HITTEST_RESIZE_RIGHT;
        if (b) return SDL_HITTEST_RESIZE_BOTTOM;
        if (t) return SDL_HITTEST_RESIZE_TOP;
    }

    if (_caption_button_at(window, *p_point) != CaptionButton::NONE) return SDL_HITTEST_NORMAL;
    if (window.imgui && ImGui::GetCurrentContext() && ImGui::IsAnyItemHovered()) return SDL_HITTEST_NORMAL;
    if (p_point->y >= window.titlebar_height) return SDL_HITTEST_NORMAL;
    for (const SDL_Rect& r : window.titlebar_interactive_rects) {
        if (SDL_PointInRect(p_point, &r)) return SDL_HITTEST_NORMAL;
    }
    return SDL_HITTEST_DRAGGABLE;
}

void WindowDriverSDL::window_show(Window& r_window)
{
    if (!r_window.handle) return;
    run_on_main([&] {
        SDL_ShowWindow(r_window.handle);
        SDL_SyncWindow(r_window.handle);
        _window_update_size(r_window);
    });
}

void WindowDriverSDL::window_hide(Window& r_window)
{
    if (r_window.handle) SDL_HideWindow(r_window.handle);
}

void WindowDriverSDL::_loading_paint(Window& r_window)
{
    SDL_Surface* surface = SDL_GetWindowSurface(r_window.handle);
    if (!surface) return;
    SDL_FillSurfaceRect(surface, nullptr, SDL_MapSurfaceRGB(surface, 0, 0, 0));

    if (r_window.frame == Frame::CUSTOM) {
        for (const CaptionButton button : { CaptionButton::MINIMIZE, CaptionButton::CLOSE }) {
            const bool close = button == CaptionButton::CLOSE;
            const bool hovered = r_window.loading_hover == button;
            const SDL_Rect rect{ surface->w - LOADING_BUTTON_WIDTH * (close ? 1 : 2), 0, LOADING_BUTTON_WIDTH, LOADING_BUTTON_HEIGHT };
            if (hovered) SDL_FillSurfaceRect(surface, &rect, close ? SDL_MapSurfaceRGB(surface, 196, 43, 28) : SDL_MapSurfaceRGB(surface, 32, 33, 35));
            const Uint32 color = hovered ? SDL_MapSurfaceRGB(surface, 255, 255, 255) : SDL_MapSurfaceRGB(surface, 115, 115, 115);
            const int x = rect.x + rect.w / 2;
            const int y = rect.h / 2;
            const int s = LOADING_BUTTON_GLYPH;
            if (!close) {
                const SDL_Rect line{ x - s, y, s * 2, 1 };
                SDL_FillSurfaceRect(surface, &line, color);
                continue;
            }
            for (int i = 0; i < s * 2; i++) {
                const SDL_Rect down{ x - s + i, y - s + i, 1, 1 };
                const SDL_Rect up{ x - s + i, y + s - 1 - i, 1, 1 };
                SDL_FillSurfaceRect(surface, &down, color);
                SDL_FillSurfaceRect(surface, &up, color);
            }
        }
    }
    SDL_UpdateWindowSurface(r_window.handle);
}

void WindowDriverSDL::window_loading_begin(Window& r_window)
{
    if (!r_window.handle) return;
    window_set_cloaked(r_window, true);
    window_show(r_window);
    r_window.loading = true;
    r_window.loading_paint = true;
    _platform_loading_changed(r_window);
    _loading_paint(r_window);
    window_set_cloaked(r_window, false);
    SDL_RaiseWindow(r_window.handle);
}

void WindowDriverSDL::window_loading_update(Window& r_window, bool p_paint)
{
    if (!r_window.handle) return;
    if (r_window.loading_paint && !p_paint) SDL_DestroyWindowSurface(r_window.handle);
    r_window.loading_paint = p_paint;

    CaptionButton hover = CaptionButton::NONE;
    if (SDL_GetMouseFocus() == r_window.handle) {
        float x = 0.0f;
        float y = 0.0f;
        SDL_GetMouseState(&x, &y);
        hover = _caption_button_at(r_window, SDL_Point{ (int)std::floor(x), (int)std::floor(y) });
    }
    if (hover == r_window.loading_hover) return;
    r_window.loading_hover = hover;
    if (p_paint) _loading_paint(r_window);
}

void WindowDriverSDL::window_loading_end(Window& r_window)
{
    if (!r_window.handle || !r_window.loading) return;
    if (r_window.loading_paint) SDL_DestroyWindowSurface(r_window.handle);
    r_window.loading = false;
    r_window.loading_paint = false;
    r_window.loading_hover = CaptionButton::NONE;
    r_window.ctrl_pressed = CaptionButton::NONE;
    _platform_loading_changed(r_window);
    if (window_is_minimized(r_window)) return;
    _window_update_size(r_window);
    r_window.resized = true;
}

void WindowDriverSDL::window_request_close(Window& r_window)
{
    r_window.close_requested = true;
}

void WindowDriverSDL::window_cancel_close(Window& r_window)
{
    r_window.close_requested = false;
}

Error WindowDriverSDL::window_set_title(Window& r_window, std::string_view p_title)
{
    using enum Error;
    if (!r_window.handle) return FAILED;
    const std::string title(p_title);
    bool set = false;
    run_on_main([&] { set = SDL_SetWindowTitle(r_window.handle, title.c_str()); });
    return set ? OK : FAILED;
}

void WindowDriverSDL::window_set_size(Window& r_window, int w, int h)
{
    if (!r_window.handle) return;
    SDL_SetWindowSize(r_window.handle, w, h);
    SDL_SyncWindow(r_window.handle);
    _window_update_size(r_window);
}

void WindowDriverSDL::window_toggle_maximize(Window& r_window)
{
    if (!r_window.handle) return;
    if (SDL_GetWindowFlags(r_window.handle) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(r_window.handle);
    else SDL_MaximizeWindow(r_window.handle);
}

void WindowDriverSDL::window_set_fullscreen(Window& r_window, Fullscreen p_mode, SDL_DisplayID p_monitor)
{
    if (!r_window.handle) return;
    if (!p_monitor) p_monitor = SDL_GetDisplayForWindow(r_window.handle);
    if (r_window.fullscreen == p_mode && (p_mode == Fullscreen::OFF || r_window.fullscreen_monitor == p_monitor)) return;
    r_window.fullscreen = p_mode;
    r_window.fullscreen_monitor = p_mode == Fullscreen::OFF ? 0 : p_monitor;

    if (p_mode == Fullscreen::OFF) {
        SDL_SetWindowFullscreen(r_window.handle, false);
        _platform_frame_changed(r_window);
    } else {
        if (SDL_GetDisplayForWindow(r_window.handle) != p_monitor) SDL_SetWindowPosition(r_window.handle, SDL_WINDOWPOS_CENTERED_DISPLAY(p_monitor), SDL_WINDOWPOS_CENTERED_DISPLAY(p_monitor));
        SDL_SetWindowFullscreenMode(r_window.handle, p_mode == Fullscreen::EXCLUSIVE ? SDL_GetDesktopDisplayMode(p_monitor) : nullptr);
        SDL_SetWindowFullscreen(r_window.handle, true);
    }
    SDL_SyncWindow(r_window.handle);
    _window_update_size(r_window);
}

void WindowDriverSDL::window_move_to_monitor(Window& r_window, SDL_DisplayID p_monitor)
{
    if (!r_window.handle || !p_monitor || r_window.fullscreen != Fullscreen::OFF) return;
    if (SDL_GetDisplayForWindow(r_window.handle) == p_monitor) return;
    SDL_Rect work{};
    if (!SDL_GetDisplayUsableBounds(p_monitor, &work)) return;
    if (window_is_maximized(r_window)) {
        SDL_RestoreWindow(r_window.handle);
        SDL_SyncWindow(r_window.handle);
    }
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(r_window.handle, &w, &h);
    SDL_SetWindowPosition(r_window.handle, work.x + std::max(0, (work.w - w) / 2), work.y + std::max(0, (work.h - h) / 2));
}

bool WindowDriverSDL::window_should_close(const Window& p_window) const
{
    return p_window.close_requested;
}

bool WindowDriverSDL::window_is_maximized(const Window& p_window) const
{
    return p_window.handle && (SDL_GetWindowFlags(p_window.handle) & SDL_WINDOW_MAXIMIZED);
}

bool WindowDriverSDL::window_is_minimized(const Window& p_window) const
{
    return p_window.handle && (SDL_GetWindowFlags(p_window.handle) & SDL_WINDOW_MINIMIZED);
}

bool WindowDriverSDL::window_is_focused(const Window& p_window) const
{
    return p_window.handle && (SDL_GetWindowFlags(p_window.handle) & SDL_WINDOW_INPUT_FOCUS);
}

bool WindowDriverSDL::window_is_visible(const Window& p_window) const
{
    if (!p_window.handle || (SDL_GetWindowFlags(p_window.handle) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED))) return false;
    if (_platform_is_cloaked(p_window)) return false;
    return p_window.width > 0 && p_window.height > 0;
}

uint32_t WindowDriverSDL::window_refresh_rate(const Window& p_window) const
{
    const SDL_DisplayMode* mode = p_window.handle ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(p_window.handle)) : nullptr;
    return mode ? (uint32_t)std::lround(mode->refresh_rate) : 0;
}

bool WindowDriverSDL::window_consume_focus_gained(Window& r_window)
{
    const bool gained = r_window.focus_gained;
    r_window.focus_gained = false;
    return gained;
}

bool WindowDriverSDL::window_consume_resized(Window& r_window)
{
    const bool resized = r_window.resized;
    r_window.resized = false;
    return resized;
}

void WindowDriverSDL::window_set_custom_titlebar(Window& r_window, bool p_enabled)
{
    if (!r_window.handle || r_window.frame == Frame::BORDERLESS || (r_window.frame == Frame::CUSTOM) == p_enabled) return;
    r_window.frame = p_enabled ? Frame::CUSTOM : Frame::SYSTEM;
    SDL_SetWindowBordered(r_window.handle, !p_enabled);
    SDL_SetWindowHitTest(r_window.handle, p_enabled ? _hit_test : nullptr, &r_window);
    _platform_frame_changed(r_window);

    if (p_enabled) {
        _window_layout_controls(r_window);
    } else {
        r_window.titlebar_height = 0;
        r_window.titlebar_interactive_rects.clear();
        r_window.has_ctrls = false;
    }
    _window_update_size(r_window);
}

void WindowDriverSDL::window_titlebar_reset(Window& r_window, int height)
{
    r_window.titlebar_height = height;
    r_window.titlebar_interactive_rects.clear();
}

void WindowDriverSDL::window_titlebar_add_rect(Window& r_window, int l, int t, int r, int b)
{
    r_window.titlebar_interactive_rects.push_back(SDL_Rect{ l, t, r - l, b - t });
}

void WindowDriverSDL::window_titlebar_set_controls(Window& r_window, SDL_Rect min, SDL_Rect max, SDL_Rect close)
{
    r_window.ctrl_min = min;
    r_window.ctrl_max = max;
    r_window.ctrl_close = close;
    r_window.has_ctrls = true;
}

void WindowDriverSDL::_grab_cursor_create(const Window& p_window)
{
    static constexpr int ART = 16;
    static constexpr const char* ROWS[ART] = {
        "................",
        "................",
        "....XX.XX.XX....",
        "...XOOXOOXOOXX..",
        "...XOOOOOOOOXOX.",
        "....XOOOOOOOOOX.",
        "...XXOOOOOOOOOX.",
        "..XOOOOOOOOOOOX.",
        "..XOOOOOOOOOOX..",
        "...XOOOOOOOOOX..",
        "....XOOOOOOOX...",
        ".....XOOOOOOX...",
        ".....XOOOOOOX...",
        ".....XXXXXXXX...",
        "................",
        "................",
    };

    const int scale = std::max(1, (int)(SDL_GetWindowDisplayScale(p_window.handle) + 0.5f));
    if (grab_cursor && grab_cursor_scale == scale) return;

    const int size = ART * 2 * scale;
    const int offset = ART * scale / 2;
    SDL_Surface* surface = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return;
    SDL_FillSurfaceRect(surface, nullptr, 0);
    for (int y = 0; y < ART; y++) {
        for (int x = 0; x < ART; x++) {
            const char c = ROWS[y][x];
            if (c == '.') continue;
            const SDL_Rect pixel{ x * scale + offset, y * scale + offset, scale, scale };
            SDL_FillSurfaceRect(surface, &pixel, c == 'X' ? 0xFF000000u : 0xFFFFFFFFu);
        }
    }
    SDL_Cursor* created = SDL_CreateColorCursor(surface, size / 2, size / 2);
    SDL_DestroySurface(surface);
    if (!created) return;
    if (grab_cursor) SDL_DestroyCursor(grab_cursor);
    grab_cursor = created;
    grab_cursor_scale = scale;
}

void WindowDriverSDL::window_set_grab_cursor(Window& r_window, bool p_enabled)
{
    const bool was = r_window.grab_cursor;
    r_window.grab_cursor = p_enabled;
    if (!r_window.handle || (!p_enabled && !was)) return;
    if (!p_enabled) {
        ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        SDL_SetCursor(grab_cursor_previous);
        return;
    }
    if (!was) {
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        grab_cursor_previous = SDL_GetCursor();
    }
    _grab_cursor_create(r_window);
    SDL_SetCursor(grab_cursor);
    SDL_ShowCursor();
}

/****************/
/**** NOTIFY ****/
/****************/

void WindowDriverSDL::window_flash(Window& r_window)
{
    if (r_window.handle && !window_is_focused(r_window)) SDL_FlashWindow(r_window.handle, SDL_FLASH_UNTIL_FOCUSED);
}

/****************/
/**** SYSTEM ****/
/****************/

std::vector<WindowDriverSDL::Monitor> WindowDriverSDL::monitors()
{
    std::vector<Monitor> list;
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    for (int i = 0; i < count; ++i) {
        const char* name = SDL_GetDisplayName(displays[i]);
        Monitor m;
        m.handle = displays[i];
        m.primary = displays[i] == primary;
        m.name = name && *name ? name : "Display " + std::to_string(i + 1);
        list.push_back(std::move(m));
    }
    SDL_free(displays);
    std::stable_partition(list.begin(), list.end(), [](const Monitor& p_m) { return p_m.primary; });
    std::vector<std::string> base;
    for (const Monitor& m : list) base.push_back(m.name);
    for (size_t i = 0; i < list.size(); ++i) {
        int same = 1;
        for (size_t j = 0; j < i; ++j) if (base[j] == base[i]) ++same;
        if (same > 1) list[i].name += " (" + std::to_string(same) + ")";
    }
    return list;
}

}
