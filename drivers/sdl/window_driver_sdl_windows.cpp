#include <drivers/sdl/window_driver_sdl.h>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>

#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

#ifndef NIIF_RESPECT_QUIET_TIME
#define NIIF_RESPECT_QUIET_TIME 0x00000080
#endif

namespace hh::drivers {

static constexpr UINT_PTR SUBCLASS_ID = 1;
static constexpr UINT NOTIFY_ICON_ID = 1;

static HWND _hwnd(const WindowDriverSDL::Window& p_window)
{
    if (!p_window.handle) return nullptr;
    return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(p_window.handle), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

static LRESULT CALLBACK _subclass_proc(HWND p_hwnd, UINT p_msg, WPARAM p_wparam, LPARAM p_lparam, UINT_PTR p_id, DWORD_PTR p_data)
{
    using Driver = WindowDriverSDL;
    Driver::Window& window = *reinterpret_cast<Driver::Window*>(p_data);
    const bool custom = window.frame == Driver::Frame::CUSTOM;

    switch (p_msg) {
        case WM_NCHITTEST: {
            if (window.loading && !custom) {
                const LRESULT hit = DefSubclassProc(p_hwnd, p_msg, p_wparam, p_lparam);
                return hit >= HTSIZEFIRST && hit <= HTSIZELAST ? HTBORDER : hit;
            }
            if (!custom) break;
            POINT cursor{ GET_X_LPARAM(p_lparam), GET_Y_LPARAM(p_lparam) };
            ScreenToClient(p_hwnd, &cursor);
            const SDL_Point point{ (int)cursor.x, (int)cursor.y };
            if (Driver::_caption_button_at(window, point) != Driver::CaptionButton::MAXIMIZE) break;
            if (Driver::_hit_test(window.handle, &point, &window) == SDL_HITTEST_NORMAL) return HTMAXBUTTON;
            break;
        }

        case WM_NCLBUTTONDOWN: {
            if (custom && p_wparam == HTMAXBUTTON) return 0;
            break;
        }

        case WM_NCLBUTTONDBLCLK: {
            if (custom && p_wparam == HTMAXBUTTON) return 0;
            if (window.loading && p_wparam == HTCAPTION) return 0;
            break;
        }

        case WM_NCLBUTTONUP: {
            if (!custom || p_wparam != HTMAXBUTTON) break;
            Driver::window_toggle_maximize(window);
            return 0;
        }

        case WM_SYSCOMMAND: {
            const WPARAM command = p_wparam & 0xFFF0;
            if (window.loading && (command == SC_SIZE || command == SC_MAXIMIZE)) return 0;
            break;
        }

        case WM_GETTITLEBARINFOEX: {
            if (!custom || window.loading || !window.has_ctrls) break;
            TITLEBARINFOEX* info = reinterpret_cast<TITLEBARINFOEX*>(p_lparam);
            DefSubclassProc(p_hwnd, p_msg, p_wparam, p_lparam);
            const auto to_screen = [&](const SDL_Rect& p_rect) {
                RECT r{ p_rect.x, p_rect.y, p_rect.x + p_rect.w, p_rect.y + p_rect.h };
                MapWindowPoints(p_hwnd, HWND_DESKTOP, reinterpret_cast<POINT*>(&r), 2);
                return r;
            };
            info->rcTitleBar = to_screen(SDL_Rect{ 0, 0, (int)window.width, window.titlebar_height });
            info->rgrect[2] = to_screen(window.ctrl_min);
            info->rgrect[3] = to_screen(window.ctrl_max);
            info->rgrect[5] = to_screen(window.ctrl_close);
            info->rgstate[2] = info->rgstate[3] = info->rgstate[5] = 0;
            return 0;
        }

        case WM_NCDESTROY: {
            RemoveWindowSubclass(p_hwnd, _subclass_proc, p_id);
            break;
        }
    }

    return DefSubclassProc(p_hwnd, p_msg, p_wparam, p_lparam);
}

/****************/
/**** WINDOW ****/
/****************/

void WindowDriverSDL::window_set_cloaked(Window& r_window, bool p_cloaked)
{
    if (!r_window.handle) return;
    const BOOL cloak = p_cloaked;
    DwmSetWindowAttribute(_hwnd(r_window), DWMWA_CLOAK, &cloak, sizeof(cloak));
}

Error WindowDriverSDL::window_set_app_icon(Window& r_window, const void* p_png, size_t p_size)
{
    using enum Error;
    (void)p_png;
    (void)p_size;
    return r_window.handle ? OK : FAILED;
}

Error WindowDriverSDL::window_set_icon_file(Window& r_window, const std::filesystem::path& p_path)
{
    using enum Error;
    ERR_FAIL_COND_V(!r_window.handle, FAILED);
    HICON big = (HICON)LoadImageW(nullptr, p_path.c_str(), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE);
    HICON mini = (HICON)LoadImageW(nullptr, p_path.c_str(), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE);
    if (!big || !mini) {
        if (big) DestroyIcon(big);
        if (mini) DestroyIcon(mini);
        return FAILED;
    }
    SendMessageW(_hwnd(r_window), WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    SendMessageW(_hwnd(r_window), WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(mini));
    if (r_window.owned_icon_big) DestroyIcon((HICON)r_window.owned_icon_big);
    if (r_window.owned_icon_small) DestroyIcon((HICON)r_window.owned_icon_small);
    r_window.owned_icon_big = big;
    r_window.owned_icon_small = mini;
    return OK;
}

Error WindowDriverSDL::window_set_titlebar_color(Window& r_window, uint32_t p_color)
{
    using enum Error;
    ERR_FAIL_COND_V(!r_window.handle, FAILED);
    const COLORREF color = p_color;
    const HRESULT result = DwmSetWindowAttribute(_hwnd(r_window), DWMWA_CAPTION_COLOR, &color, sizeof(color));
    ERR_FAIL_COND_V_MSG(FAILED(result), FAILED, "Failed to set the window titlebar color - DWMWA_CAPTION_COLOR requires Windows 11 (build 22000+).");
    return OK;
}

/****************/
/**** NOTIFY ****/
/****************/

void WindowDriverSDL::notify(Window& r_window, const std::string& p_title, const std::string& p_message)
{
    const HWND hwnd = _hwnd(r_window);
    if (!hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = NOTIFY_ICON_ID;

    if (!r_window.notify_icon_added) {
        HICON icon = (HICON)SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0);
        if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
        if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICON);
        if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
        nid.uFlags = NIF_ICON | NIF_TIP;
        nid.hIcon = icon;
        wcsncpy_s(nid.szTip, L"Hammerhead", _TRUNCATE);
        if (!Shell_NotifyIconW(NIM_ADD, &nid)) return;
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
        r_window.notify_icon_added = true;
    }

    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    wcsncpy_s(nid.szInfoTitle, utf8_to_wide(p_title).c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, utf8_to_wide(p_message).c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

/****************/
/**** SYSTEM ****/
/****************/

bool WindowDriverSDL::shift_held()
{
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
}

/******************/
/**** PLATFORM ****/
/******************/

void WindowDriverSDL::_platform_window_created(Window& r_window)
{
    SetWindowSubclass(_hwnd(r_window), _subclass_proc, SUBCLASS_ID, reinterpret_cast<DWORD_PTR>(&r_window));
}

void WindowDriverSDL::_platform_window_free(Window& r_window)
{
    const HWND hwnd = _hwnd(r_window);
    RemoveWindowSubclass(hwnd, _subclass_proc, SUBCLASS_ID);
    if (r_window.notify_icon_added) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd;
        nid.uID = NOTIFY_ICON_ID;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        r_window.notify_icon_added = false;
    }
    if (r_window.owned_icon_big) DestroyIcon((HICON)r_window.owned_icon_big);
    if (r_window.owned_icon_small) DestroyIcon((HICON)r_window.owned_icon_small);
    r_window.owned_icon_big = nullptr;
    r_window.owned_icon_small = nullptr;
}

void WindowDriverSDL::_platform_frame_changed(Window& r_window)
{
    const DWORD corner = r_window.frame != Frame::SYSTEM ? DWMWCP_ROUND : 0;
    DwmSetWindowAttribute(_hwnd(r_window), DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
}

void WindowDriverSDL::_platform_loading_changed(Window& r_window)
{
    if (r_window.fullscreen != Fullscreen::OFF || !r_window.resizable) return;
    const HWND hwnd = _hwnd(r_window);
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, r_window.loading ? style & ~(LONG_PTR)WS_MAXIMIZEBOX : style | WS_MAXIMIZEBOX);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool WindowDriverSDL::_platform_is_cloaked(const Window& p_window)
{
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(_hwnd(p_window), DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
}

}
