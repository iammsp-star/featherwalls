/* Windows 10 and 11: starts and stops everything, draws, sleeps and listens to Windows.
 * windows_screens.c has the windows behind the desktop icons, windows_tray.c the controls. */
#include "windows_parts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wtsapi32.h>
#include <GL/gl.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#define CHECK_TIMER 1
#define CHECK_EVERY_MS 500
/* With a check every half second, this many failures in a row take about ten seconds. */
#define TOO_MANY_TROUBLES 20

/* GUID_CONSOLE_DISPLAY_STATE in winnt.h, whose own definition needs another library. */
static const GUID display_state = {
    0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};

struct fw_windows fw;
static HWINEVENTHOOK hook;
static HPOWERNOTIFY power;
static UINT taskbar_created;
static HANDLE all_done; /* tells the console's thread that fw_close has finished */

void *fw_find_gl(const char *name) {
    /* Windows' own library has only OpenGL 1.1, and the driver has only what is newer. For an
     * unknown name some drivers answer 1, 2, 3 or -1 instead of NULL. */
    INT_PTR address = (INT_PTR)wglGetProcAddress(name);
    if (address < -1 || address > 3) return (void *)address;
    return (void *)GetProcAddress(GetModuleHandleA("opengl32.dll"), name);
}

int fw_fail_windows(const char *doing) {
    return fw_fail("Windows could not %s (error %lu)", doing, GetLastError());
}

/* An empty message is enough to end the waiting. */
void fw_wake(void) { PostMessageW(fw.control, WM_NULL, 0, 0); }

int fw_is_still(void) { return fw.hidden || fw.paused; }

void fw_notice(int32_t what) { fw.notices |= 1u << what; }

void fw_repaint(void) {
    for (int i = 0; i < fw.count; i++) fw.screens[i].painted = 0;
    fw_notice(FW_REDRAW);
}

/* ---- Messages ---- */

static void set_unseen(int reason, int on) {
    int before = fw.unseen;
    fw.unseen = on ? fw.unseen | reason : fw.unseen & ~reason;
    if (fw.unseen && !before) KillTimer(fw.control, CHECK_TIMER);
    if (!fw.unseen && before) {
        SetTimer(fw.control, CHECK_TIMER, CHECK_EVERY_MS, NULL);
        fw_repaint(); /* the graphics card may have forgotten the picture */
    }
    fw.recheck = 1;
}

static void on_power(WPARAM what, LPARAM details) {
    if (what == PBT_APMSUSPEND) set_unseen(FW_SUSPENDED, 1);
    if (what == PBT_APMRESUMEAUTOMATIC || what == PBT_APMRESUMESUSPEND)
        set_unseen(FW_SUSPENDED, 0);
    if (what == PBT_POWERSETTINGCHANGE) {
        const POWERBROADCAST_SETTING *setting = (const POWERBROADCAST_SETTING *)details;
        if (IsEqualGUID(&setting->PowerSetting, &display_state))
            set_unseen(FW_DISPLAY_OFF, setting->Data[0] == 0);
    }
}

/* ---- OpenGL ---- */

/* From the extension GL_ARB_robustness. NULL if the driver cannot tell us that it restarted. */
static GLenum(APIENTRY *reset_status)(void);

/* After the graphics driver crashes, hangs or is updated, OpenGL silently draws nothing. A context
 * made this way can tell us about it. */
static HGLRC make_context(HDC picture) {
    static const int wishes[] = {
        0x2094, 0x4,    /* WGL_CONTEXT_FLAGS_ARB: robust access */
        0x8256, 0x8252, /* the reset strategy: lose the context on a reset */
        0};
    HGLRC simple = wglCreateContext(picture);
    reset_status = NULL;
    if (!simple || !wglMakeCurrent(picture, simple)) return simple;
    HGLRC(WINAPI * make)(HDC, HGLRC, const int *) =
        (HGLRC(WINAPI *)(HDC, HGLRC, const int *))fw_find_gl("wglCreateContextAttribsARB");
    HGLRC robust = make ? make(picture, NULL, wishes) : NULL;
    if (!robust) return simple;
    wglMakeCurrent(picture, robust);
    wglDeleteContext(simple);
    reset_status = (GLenum(APIENTRY *)(void))fw_find_gl("glGetGraphicsResetStatusARB");
    return robust;
}

static int driver_restarted(void) {
    return !fw.preview && reset_status && wglGetCurrentContext() && reset_status() != GL_NO_ERROR;
}

static int start_opengl(void) {
    fw.context = make_context(fw.picture);
    if (!fw.context) return fw_fail_windows("start OpenGL");
    return fw_use(fw.picture) || fw_picture_start() ? -1 : 0;
}

static void stop_opengl(void) {
    if (!fw.context) return;
    wglMakeCurrent(fw.picture, fw.context);
    fw_picture_stop();
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(fw.context);
    fw.context = NULL;
}

/* An update of the driver can take minutes, so this tries again at every check until it works.
 * Until then Windows has only its own OpenGL 1.1, which fw_picture_start refuses. */
static void replace_opengl(void) {
    fw.lost = 1;
    stop_opengl();
    if (start_opengl()) {
        stop_opengl();
        return;
    }
    fw.lost = 0;
    fw.troubles = 0;
    fw_repaint();
    fw_notice(FW_RESTARTED);
}

static void quit(void) {
    fw.closed = 1;
    EndMenu(); /* an open menu would keep us waiting */
}

static LRESULT CALLBACK on_control(HWND window, UINT message, WPARAM a, LPARAM b) {
    if (taskbar_created && message == taskbar_created) { /* Explorer has restarted */
        fw.tray = 0;
        fw.recheck = 1;
        return 0;
    }
    switch (message) {
    case WM_TIMER:
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        fw.recheck = 1;
        return 0;
    case WM_POWERBROADCAST:
        if (!fw.preview) on_power(a, b);
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (a == WTS_SESSION_LOCK) set_unseen(FW_LOCKED, 1);
        if (a == WTS_SESSION_UNLOCK) set_unseen(FW_LOCKED, 0);
        return 0;
    case FW_TRAY_MESSAGE:
        /* NIN_SELECT is a left click, NIN_KEYSELECT the Enter key */
        if (LOWORD(b) == WM_CONTEXTMENU || LOWORD(b) == WM_USER || LOWORD(b) == (WM_USER | 1))
            fw.menu = 1;
        return 0;
    case WM_ENDSESSION: /* logging out or shutting down */
        if (a) quit();
        return 0;
    case WM_CLOSE:
        quit();
        return 0;
    }
    return DefWindowProcW(window, message, a, b);
}

static LRESULT CALLBACK on_screen(HWND window, UINT message, WPARAM a, LPARAM b) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1; /* we paint everything ourselves, so clearing would only flicker */
    case WM_SIZE:
        if (!fw.preview) break;
        fw.screens[0].covered = a == SIZE_MINIMIZED;
        if (a != SIZE_MINIMIZED) SetRect(&fw.screens[0].area, 0, 0, LOWORD(b), HIWORD(b));
        return 0;
    case WM_KEYDOWN:
        if (a == VK_ESCAPE) quit();
        return 0;
    case WM_CLOSE: /* fw_close destroys the window */
        quit();
        return 0;
    }
    return DefWindowProcW(window, message, a, b);
}

/* Windows calls this on a thread of its own, and may end the program when it returns. */
static BOOL WINAPI on_console(DWORD what) {
    PostMessageW(fw.control, WM_CLOSE, 0, 0);
    if (what != CTRL_C_EVENT && what != CTRL_BREAK_EVENT) WaitForSingleObject(all_done, 4000);
    return TRUE;
}

/* Another window came to the front, was minimized, restored or moved. */
static void CALLBACK on_window_event(HWINEVENTHOOK h, DWORD event, HWND window, LONG object,
                                     LONG child, DWORD thread, DWORD time) {
    (void)h, (void)event, (void)window, (void)object, (void)child, (void)thread, (void)time;
    fw.recheck = 1;
}

/* ---- Open and close ---- */

int fw_prepare_picture(HDC picture) {
    /* A flat picture needs no depth or stencil, which saves memory. */
    PIXELFORMATDESCRIPTOR format = {0};
    format.nSize = sizeof format;
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    int index = ChoosePixelFormat(picture, &format);
    if (!index || !SetPixelFormat(picture, index, &format))
        return fw_fail_windows("find a picture format for OpenGL");
    return 0;
}

int fw_use(HDC picture) {
    if (wglGetCurrentDC() == picture) return 0;
    if (!wglMakeCurrent(picture, fw.context)) return fw_fail_windows("draw to the window");
    /* Windows itself prevents tearing. Our timer sets the pace, so the driver must not wait for
     * the screen as well: some drivers keep the processor busy while they do. */
    static BOOL(WINAPI * set_interval)(int);
    if (!set_interval) set_interval = (BOOL(WINAPI *)(int))fw_find_gl("wglSwapIntervalEXT");
    if (set_interval) set_interval(0);
    return 0;
}

/* Real pixels on every monitor, not sizes that Windows stretches. */
static void use_real_pixels(void) {
    BOOL(WINAPI * set)(HANDLE) = (BOOL(WINAPI *)(HANDLE))(void *)GetProcAddress(
        GetModuleHandleA("user32.dll"), "SetProcessDpiAwarenessContext");
    const HANDLE per_monitor_v2 = (HANDLE)-4;
    if (!set || !set(per_monitor_v2)) SetProcessDPIAware();
}

static int register_class(const wchar_t *name, WNDPROC on_message) {
    WNDCLASSW class = {0};
    class.style = CS_OWNDC;
    class.lpfnWndProc = on_message;
    class.hInstance = GetModuleHandleW(NULL);
    class.hCursor = LoadCursor(NULL, IDC_ARROW);
    class.lpszClassName = name;
    if (!RegisterClassW(&class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return fw_fail_windows("prepare the window");
    return 0;
}

static int open_control(void) {
    use_real_pixels();
    if (register_class(L"FeatherWallControl", on_control)) return -1;
    if (register_class(L"FeatherWallScreen", on_screen)) return -1;
    fw.control = CreateWindowExW(WS_EX_TOOLWINDOW, L"FeatherWallControl", L"FeatherWall", WS_POPUP,
                                 0, 0, 1, 1, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!fw.control) return fw_fail_windows("make a window");
    fw.picture = GetDC(fw.control);
    if (fw_prepare_picture(fw.picture)) return -1;
    if (start_opengl()) return -1;

    /* The usual timer can be 15 ms late, which is half a frame. The exact one needs Windows 10. */
    fw.timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    if (!fw.timer) fw.timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    if (!fw.timer) return fw_fail_windows("make a timer");
    all_done = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetConsoleCtrlHandler(on_console, TRUE);
    return 0;
}

static int open_preview(void) {
    struct fw_screen *screen = &fw.screens[0];
    fw.count = 1;
    screen->window = CreateWindowExW(0, L"FeatherWallScreen", L"FeatherWall preview",
                                     WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                     CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL,
                                     GetModuleHandleW(NULL), NULL);
    if (!screen->window) return fw_fail_windows("make the window");
    screen->picture = GetDC(screen->window);
    if (fw_prepare_picture(screen->picture) || fw_use(screen->picture)) return -1;
    ShowWindow(screen->window, SW_SHOWMAXIMIZED);
    return 0;
}

static int open_wallpaper(const uint8_t *login, size_t len) {
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    /* These only save power or time, so it is fine if one is refused. */
    WTSRegisterSessionNotification(fw.control, NOTIFY_FOR_THIS_SESSION);
    power = RegisterPowerSettingNotification(fw.control, &display_state,
                                             DEVICE_NOTIFY_WINDOW_HANDLE);
    hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, NULL,
                           on_window_event, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    /* There is no event for every way to cover the desktop, so also look now and then. */
    if (!SetTimer(fw.control, CHECK_TIMER, CHECK_EVERY_MS, NULL))
        return fw_fail_windows("make a timer");
    fw_tray_open(login, len);
    return fw_screens_check();
}

int32_t fw_open(int32_t preview, const uint8_t *login, size_t len) {
    if (fw.control) return fw_fail("the wallpaper is already open");
    if (!preview) {
        HANDLE only_one = CreateMutexW(NULL, FALSE, L"Local\\FeatherWall");
        if (only_one && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(only_one);
            return fw_fail("FeatherWall is already running. Its icon is near the clock");
        }
        fw.only_one = only_one;
    }
    fw.preview = preview != 0;
    if (open_control() || (preview ? open_preview() : open_wallpaper(login, len))) {
        fw_close(); /* keeps the error message */
        return -1;
    }
    return 0;
}

void fw_close(void) {
    if (hook) UnhookWinEvent(hook);
    if (power) UnregisterPowerSettingNotification(power);
    hook = NULL;
    power = NULL;
    if (fw.control && !fw.preview) {
        WTSUnRegisterSessionNotification(fw.control);
        fw_tray_close();
    }
    stop_opengl();
    fw_screens_close();
    if (fw.timer) CloseHandle(fw.timer);
    if (fw.control) DestroyWindow(fw.control);
    if (fw.only_one) CloseHandle(fw.only_one);
    memset(&fw, 0, sizeof fw);
    if (all_done) SetEvent(all_done);
}

size_t fw_describe(uint8_t *out, size_t cap) {
    if (!fw.context) return fw_copy("not open", out, cap);
    char picture[400], text[460];
    fw_picture_describe(picture, sizeof picture);
    if (fw.preview) {
        snprintf(text, sizeof text, "Windows, %s", picture);
    } else {
        snprintf(text, sizeof text, "Windows, %d monitor%s, %s", fw.count, fw.count == 1 ? "" : "s",
                 picture);
    }
    return fw_copy(text, out, cap);
}

/* ---- Drawing ---- */

/* A screen that fails is closed, and the next check makes a new one. */
static int give_up_on(struct fw_screen *screen) {
    if (fw.preview || ++fw.troubles >= TOO_MANY_TROUBLES) return -1;
    fw_screen_close(screen);
    return 0;
}

int32_t fw_draw(float seconds, int32_t percent) {
    if (fw.lost) return 0;
    for (int i = 0; i < fw.count; i++) {
        struct fw_screen *screen = &fw.screens[i];
        int width = screen->area.right - screen->area.left;
        int height = screen->area.bottom - screen->area.top;
        if (!screen->window || (screen->covered && screen->painted) || width < 1 || height < 1)
            continue;
        if (fw_use(screen->picture)) {
            if (driver_restarted()) break;
            if (give_up_on(screen)) return -1;
            continue;
        }
        fw_picture_resize(width, height);
        if (fw_picture_draw(seconds, percent)) {
            if (driver_restarted()) break; /* the next check repairs it */
            return -1;
        }
        screen->drawn = 1;
    }
    return 0;
}

int32_t fw_show(void) {
    if (fw.lost) return 0;
    if (!fw.context) return fw_fail("the wallpaper is not open");
    for (int i = 0; i < fw.count; i++) {
        struct fw_screen *screen = &fw.screens[i];
        if (!screen->drawn) continue;
        screen->drawn = 0;
        /* Some drivers only show the window they are drawing to at the moment. */
        if (fw_use(screen->picture) == 0 && SwapBuffers(screen->picture)) {
            screen->painted = 1;
            fw.troubles = 0;
        } else {
            fw_fail_windows("show the picture");
            if (give_up_on(screen)) return -1;
        }
    }
    return 0;
}

/* ---- Waiting ---- */

static int is_hidden(void) {
    if (fw.unseen || fw.menu || fw.lost) return 1;
    for (int i = 0; i < fw.count; i++)
        if (fw.screens[i].window && !fw.screens[i].covered) return 0;
    return 1;
}

/* The next thing to report, one at a time. */
static int32_t next_notice(void) {
    if (fw.closed) return FW_CLOSED;
    /* Before anything that leads to drawing, because there is no wallpaper to draw. */
    if (fw.notices & 1u << FW_RESTARTED) {
        fw.notices &= ~(1u << FW_RESTARTED);
        return FW_RESTARTED;
    }
    int hidden = is_hidden(), changed = hidden != fw.hidden;
    fw.hidden = hidden;
    fw_video_pause(fw_is_still());
    if (changed) return hidden ? FW_COVERED : FW_VISIBLE;
    int frame = fw_video_check();
    if (frame < 0) return -1;
    if (frame) fw_notice(FW_FRAME);
    for (int32_t what = 0; what < 32; what++) {
        if (fw.notices & 1u << what) {
            fw.notices &= ~(1u << what);
            return what;
        }
    }
    return FW_NOTHING;
}

int32_t fw_wait(int64_t timeout_ns) {
    if (!fw.control) return fw_fail("the wallpaper is not open");
    if (fw.menu && fw.hidden) {
        /* Windows keeps us here while the menu is open. We have already reported the pause, so
         * the animation continues where it stopped instead of jumping ahead. */
        fw_tray_menu();
        fw.menu = 0;
    }
    int32_t notice = next_notice();
    if (notice) return notice;
    if (timeout_ns != 0) {
        DWORD timers = 0;
        if (timeout_ns > 0) {
            /* Negative means "from now", in steps of 100 ns. Rounded up, so we never wake early. */
            LARGE_INTEGER due = {.QuadPart = -((timeout_ns + 99) / 100)};
            if (!SetWaitableTimer(fw.timer, &due, 0, NULL, NULL, FALSE))
                return fw_fail_windows("set the timer");
            timers = 1;
        }
        if (MsgWaitForMultipleObjectsEx(timers, &fw.timer, INFINITE, QS_ALLINPUT,
                                        MWMO_INPUTAVAILABLE) == WAIT_FAILED)
            return fw_fail_windows("wait for the next frame");
    }
    MSG message;
    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    if (fw.recheck && !fw.preview && !fw.closed) {
        fw.recheck = 0;
        if (!fw.unseen && (fw.lost || driver_restarted())) replace_opengl();
        if (!fw.unseen && fw_screens_check() && ++fw.troubles >= TOO_MANY_TROUBLES) return -1;
    }
    return next_notice();
}

/* ---- Start ---- */

int main(int argc, char **argv, char **environment); /* Blood makes this one */

/* We are linked as a windowed program, so that starting at login opens no terminal. If somebody
 * did start us from a terminal, we write to it. */
int WINAPI WinMain(HINSTANCE module, HINSTANCE before, LPSTR line, int show) {
    (void)module, (void)before, (void)line, (void)show;
    const DWORD outputs[] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    HANDLE given[2];
    for (int i = 0; i < 2; i++) given[i] = GetStdHandle(outputs[i]);
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        for (int i = 0; i < 2; i++) {
            if (GetFileType(given[i]) != FILE_TYPE_UNKNOWN) {
                SetStdHandle(outputs[i], given[i]); /* a file or a pipe */
                continue;
            }
            HANDLE console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                         0, NULL);
            if (console != INVALID_HANDLE_VALUE) SetStdHandle(outputs[i], console);
        }
    }
    return main(__argc, __argv, _environ);
}
