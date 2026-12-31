#pragma once
#include <core/base/error.h>
#include <SDL3/SDL.h>
#include <atomic>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hh::drivers {

struct WindowDriverSDL
{
    /***************/
    /**** SETUP ****/
    /***************/

    struct Window;

    std::vector<Window*> windows;
    SDL_Cursor* grab_cursor = nullptr;
    SDL_Cursor* grab_cursor_previous = nullptr;
    int grab_cursor_scale = 0;

    Error initialize();
    void shutdown();
    void poll_events();
    bool wait_events(uint32_t p_timeout_ms);
    void _process_event(const SDL_Event& p_event);

    static std::wstring utf8_to_wide(std::string_view p_text);
    static std::string wide_to_utf8(std::wstring_view p_text);

    template <typename F>
    static bool run_on_main(F p_function)
    {
        return SDL_RunOnMainThread([](void* p_data) { (*static_cast<F*>(p_data))(); }, &p_function, true);
    }

    /****************/
    /**** WINDOW ****/
    /****************/

    static constexpr int CAPTION_BUTTON_WIDTH = 46;
    static constexpr int CAPTION_BUTTON_HEIGHT = 34;
    static constexpr int LOADING_BUTTON_WIDTH = 46;
    static constexpr int LOADING_BUTTON_HEIGHT = 28;
    static constexpr int LOADING_BUTTON_GLYPH = 5;
    static constexpr float RESIZE_BORDER = 8.0f;

    enum class CaptionButton : uint32_t { NONE, MINIMIZE, CLOSE, MAXIMIZE };

    enum class Frame : uint8_t { SYSTEM, CUSTOM, BORDERLESS };
    enum class Fullscreen : uint8_t { OFF, BORDERLESS, EXCLUSIVE };

    struct WindowCreateInfo {
        std::string title;
        int width = 1280;
        int height = 720;
        Frame frame = Frame::SYSTEM;
        bool resizable = true;
        bool centered = false;
        bool imgui = false;
    };

    struct Window {
        SDL_Window* handle = nullptr;
        std::atomic<bool> close_requested = false;
        uint32_t width = 0;
        uint32_t height = 0;

        Frame frame = Frame::SYSTEM;
        bool resizable = true;
        bool imgui = false;

        int titlebar_height = 0;
        std::vector<SDL_Rect> titlebar_interactive_rects;

        SDL_Rect ctrl_min{}, ctrl_max{}, ctrl_close{};
        bool has_ctrls = false;
        CaptionButton ctrl_pressed = CaptionButton::NONE;

        bool focus_gained = false;
        bool resized = false;
        bool notify_icon_added = false;
        bool grab_cursor = false;

        bool loading = false;
        bool loading_paint = false;
        CaptionButton loading_hover = CaptionButton::NONE;

        void* owned_icon_big = nullptr;
        void* owned_icon_small = nullptr;

        Fullscreen fullscreen = Fullscreen::OFF;
        SDL_DisplayID fullscreen_monitor = 0;
    };

    static SDL_HitTestResult SDLCALL _hit_test(SDL_Window* p_handle, const SDL_Point* p_point, void* p_data);
    static CaptionButton _caption_button_at(const Window& p_window, SDL_Point p_client);
    static void _caption_button_press(Window& r_window, CaptionButton p_button);
    static bool _caption_button_event(Window& r_window, const SDL_Event& p_event);
    static void _window_update_size(Window& r_window);
    static void _window_layout_controls(Window& r_window);
    static void _loading_paint(Window& r_window);
    void _grab_cursor_create(const Window& p_window);

    Error window_create(Window& r_window, const WindowCreateInfo& p_ci);
    void window_free(Window& r_window);
    void window_show(Window& r_window);
    void window_loading_begin(Window& r_window);
    void window_loading_update(Window& r_window, bool p_paint);
    void window_loading_end(Window& r_window);
    void window_hide(Window& r_window);
    void window_set_cloaked(Window& r_window, bool p_cloaked);
    void window_focus(Window& r_window);
    void window_request_close(Window& r_window);
    void window_cancel_close(Window& r_window);

    Error window_set_app_icon(Window& r_window, const void* p_png, size_t p_size);
    Error window_set_icon_file(Window& r_window, const std::filesystem::path& p_path);
    Error window_set_title(Window& r_window, std::string_view p_title);
    Error window_set_titlebar_color(Window& r_window, uint32_t p_color);
    void window_set_size(Window& r_window, int w, int h);
    void window_set_minimum_size(Window& r_window, int w, int h);
    void window_minimize(Window& r_window);
    void window_set_grab_cursor(Window& r_window, bool p_enabled);
    static void window_toggle_maximize(Window& r_window);
    void window_set_fullscreen(Window& r_window, Fullscreen p_mode, SDL_DisplayID p_monitor = 0);
    void window_move_to_monitor(Window& r_window, SDL_DisplayID p_monitor);

    bool window_should_close(const Window& p_window) const;
    bool window_is_maximized(const Window& p_window) const;
    bool window_is_minimized(const Window& p_window) const;
    bool window_is_focused(const Window& p_window) const;
    bool window_is_visible(const Window& p_window) const;
    bool window_has_custom_titlebar(const Window& p_window) const;
    uint32_t window_refresh_rate(const Window& p_window) const;
    bool window_consume_focus_gained(Window& r_window);
    bool window_consume_resized(Window& r_window);

    void window_set_custom_titlebar(Window& r_window, bool p_enabled);
    void window_titlebar_reset(Window& r_window, int height);
    void window_titlebar_add_rect(Window& r_window, int left, int top, int right, int bottom);
    void window_titlebar_set_controls(Window& r_window, SDL_Rect min, SDL_Rect max, SDL_Rect close);

    /****************/
    /**** NOTIFY ****/
    /****************/

    void notify(Window& r_window, const std::string& p_title, const std::string& p_message);
    void window_flash(Window& r_window);

    /****************/
    /**** SYSTEM ****/
    /****************/

    struct Monitor {
        std::string name;
        SDL_DisplayID handle = 0;
        bool primary = false;
    };

    static std::vector<Monitor> monitors();
    static bool shift_held();

    /******************/
    /**** PLATFORM ****/
    /******************/

    static void _platform_window_created(Window& r_window);
    static void _platform_window_free(Window& r_window);
    static void _platform_frame_changed(Window& r_window);
    static void _platform_loading_changed(Window& r_window);
    static bool _platform_is_cloaked(const Window& p_window);
};

}
