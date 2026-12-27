/* Windows: one window per monitor between the desktop icons and Windows' own wallpaper, and the
 * question whether anybody can see them. */
#include "windows_parts.h"
#include <dwmapi.h>

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif

/* Where our windows live. */
static HWND parent, icons;

/* ---- Behind the icons ---- */

static BOOL CALLBACK find_icons_window(HWND top, LPARAM out) {
    if (!FindWindowExW(top, NULL, L"SHELLDLL_DefView", NULL)) return TRUE;
    *(HWND *)out = top;
    return FALSE;
}

/* Fails while Explorer is not running, for example during a restart or early at login. */
static int find_place(void) {
    parent = icons = NULL;
    HWND progman = FindWindowW(L"Progman", NULL);
    if (!progman) return -1;
    /* Asks Explorer to split the icons from the wallpaper. Harmless if it already did. */
    DWORD_PTR answer = 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 1, SMTO_NORMAL, 1000, &answer);
    /* Windows 11 24H2 and later: icons and wallpaper are both children of Progman. */
    if (GetWindowLongPtrW(progman, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) {
        icons = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
        if (icons) parent = progman;
        return icons ? 0 : -1;
    }
    /* Before that: the wallpaper is the WorkerW just below the window that has the icons. */
    HWND top = NULL;
    EnumWindows(find_icons_window, (LPARAM)&top);
    if (top) parent = FindWindowExW(NULL, top, L"WorkerW", NULL);
    return parent ? 0 : -1;
}

/* Windows' own wallpaper can come back above ours, for example after the user picks a new one. */
static int is_under_windows_wallpaper(void) {
    wchar_t name[16] = L"";
    HWND next = icons ? GetWindow(icons, GW_HWNDNEXT) : NULL;
    return next && GetClassNameW(next, name, 16) && !lstrcmpW(name, L"WorkerW");
}

/* Puts the window over its monitor, just below the icons. */
static int place(struct fw_screen *screen) {
    RECT r = screen->area;
    MapWindowPoints(NULL, parent, (POINT *)&r, 2);
    screen->painted = 0;
    fw_notice(FW_REDRAW);
    if (!SetWindowPos(screen->window, icons ? icons : HWND_TOP, r.left, r.top, r.right - r.left,
                      r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW))
        return fw_fail_windows("place the wallpaper window");
    return 0;
}

static int open_screen(struct fw_screen *screen) {
    /* Clicks pass through, no taskbar button, never focused. Windows shows a child of Progman
     * only if it is layered, and wants that done before the window gets its parent. */
    screen->window = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT,
        L"FeatherWallScreen", L"FeatherWall", WS_POPUP, 0, 0, 1, 1, NULL, NULL,
        GetModuleHandleW(NULL), NULL);
    if (!screen->window) return fw_fail_windows("make the wallpaper window");
    SetLayeredWindowAttributes(screen->window, 0, 255, LWA_ALPHA);
    SetWindowLongPtrW(screen->window, GWL_STYLE, WS_CHILD);
    if (!SetParent(screen->window, parent)) {
        fw_fail_windows("put the wallpaper behind the desktop icons");
        fw_screen_close(screen);
        return -1;
    }
    screen->picture = GetDC(screen->window);
    if (fw_prepare_picture(screen->picture) || place(screen)) {
        fw_screen_close(screen);
        return -1;
    }
    return 0;
}

void fw_screen_close(struct fw_screen *screen) {
    if (screen->picture && fw.context && wglGetCurrentDC() == screen->picture) fw_use(fw.picture);
    if (screen->window) DestroyWindow(screen->window);
    screen->window = NULL;
    screen->picture = NULL;
    screen->drawn = 0;
}

void fw_screens_close(void) {
    for (int i = 0; i < fw.count; i++) fw_screen_close(&fw.screens[i]);
    fw.count = 0;
    if (parent) RedrawWindow(parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    parent = icons = NULL;
}

/* ---- Monitors ---- */

struct monitors {
    int count;
    RECT area[FW_MAX_SCREENS], work[FW_MAX_SCREENS];
};

static BOOL CALLBACK add_monitor(HMONITOR monitor, HDC dc, LPRECT r, LPARAM out) {
    (void)dc, (void)r;
    struct monitors *all = (struct monitors *)out;
    MONITORINFO info = {.cbSize = sizeof info};
    if (GetMonitorInfoW(monitor, &info)) {
        all->area[all->count] = info.rcMonitor;
        all->work[all->count] = info.rcWork;
        all->count++;
    }
    return all->count < FW_MAX_SCREENS;
}

/* Creates, moves and closes windows until there is one on each monitor. It compares with the
 * real windows, so it also repairs what Explorer moved or destroyed. */
static int match_monitors(void) {
    struct monitors now = {0};
    EnumDisplayMonitors(NULL, NULL, add_monitor, (LPARAM)&now);
    while (fw.count > now.count) fw_screen_close(&fw.screens[--fw.count]);
    while (fw.count < now.count) fw.screens[fw.count++] = (struct fw_screen){0};

    int attached = parent && IsWindow(parent) && (!icons || GetParent(icons) == parent);
    for (int i = 0; i < fw.count; i++)
        if (!attached || !IsWindow(fw.screens[i].window)) fw_screen_close(&fw.screens[i]);
    if (!attached && find_place()) return 0; /* no trouble, Explorer needs more time */

    int raise = is_under_windows_wallpaper();
    for (int i = 0; i < fw.count; i++) {
        struct fw_screen *screen = &fw.screens[i];
        screen->area = now.area[i];
        screen->work = now.work[i];
        RECT real;
        if (!screen->window) {
            if (open_screen(screen)) return -1;
        } else if (raise || !GetWindowRect(screen->window, &real) ||
                   !EqualRect(&real, &screen->area)) {
            if (place(screen)) return -1;
        }
    }
    return 0;
}

/* ---- Covered ---- */

/* True if nothing can be seen through the window. When in doubt it says no: drawing for nothing
 * costs a little power, but a wallpaper that stands still looks broken. */
static int is_solid(HWND window) {
    if (!IsWindowVisible(window) || IsIconic(window)) return 0;
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (style & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) return 0; /* overlays */
    if (style & WS_EX_LAYERED) {
        COLORREF key;
        BYTE alpha = 0;
        DWORD use = 0;
        if (!GetLayeredWindowAttributes(window, &key, &alpha, &use)) return 0;
        if (use & LWA_COLORKEY || (use & LWA_ALPHA && alpha < 255)) return 0;
    }
    /* Windows 10 and 11 keep some invisible windows "cloaked", also those on other desktops. */
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked)
        return 0;
    return 1;
}

/* Cuts one window out of what is left of each screen. EnumWindows starts with the top window. */
static BOOL CALLBACK cut_out(HWND window, LPARAM out) {
    HRGN *left = (HRGN *)out;
    /* The desktop itself. What comes after it is below it, for example after Windows+D. */
    if (IsWindowVisible(window) && FindWindowExW(window, NULL, L"SHELLDLL_DefView", NULL))
        return FALSE;
    wchar_t name[16] = L"";
    GetClassNameW(window, name, 16);
    if (!lstrcmpW(name, L"WorkerW") || !is_solid(window)) return TRUE;
    RECT r; /* GetWindowRect would count the invisible border that is used for resizing */
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) &&
        !GetWindowRect(window, &r))
        return TRUE;
    if (IsRectEmpty(&r)) return TRUE;
    InflateRect(&r, 4, 4); /* a thin crack between two windows is not worth drawing for */
    HRGN shape = CreateRectRgnIndirect(&r);
    if (!shape) return TRUE;
    for (int i = 0; i < fw.count; i++) CombineRgn(left[i], left[i], shape, RGN_DIFF);
    DeleteObject(shape);
    return TRUE;
}

/* The taskbar does not count, so a maximized window covers its screen. */
static void find_covered(void) {
    HRGN left[FW_MAX_SCREENS];
    for (int i = 0; i < fw.count; i++) left[i] = CreateRectRgnIndirect(&fw.screens[i].work);
    EnumWindows(cut_out, (LPARAM)left);
    for (int i = 0; i < fw.count; i++) {
        RECT box;
        fw.screens[i].covered = GetRgnBox(left[i], &box) == NULLREGION;
        DeleteObject(left[i]);
    }
}

int fw_screens_check(void) {
    if (!fw.tray) fw_tray_update();
    if (match_monitors()) return -1;
    find_covered();
    return 0;
}
