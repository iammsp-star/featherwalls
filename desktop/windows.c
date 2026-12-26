/* Windows: the preview window. The wallpaper behind the desktop icons is not written yet. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include "picture.h"
#include <stdio.h>
#include <string.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

static struct {
    HWND window;
    HDC picture;
    HGLRC context;
    HANDLE timer;
    int32_t noticed; /* what fw_wait will report */
} fw;

void *fw_find_gl(const char *name) {
    /* Windows' own library has only OpenGL 1.1, and the driver has only what is newer. For an
     * unknown name some drivers answer 1, 2, 3 or -1 instead of NULL. */
    INT_PTR address = (INT_PTR)wglGetProcAddress(name);
    if (address < -1 || address > 3) return (void *)address;
    return (void *)GetProcAddress(GetModuleHandleA("opengl32.dll"), name);
}

static int fail_windows(const char *doing) {
    return fw_fail("Windows could not %s (error %lu)", doing, GetLastError());
}

static LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM a, LPARAM b) {
    switch (message) {
    case WM_SIZE:
        if (a == SIZE_MINIMIZED) {
            fw.noticed = FW_COVERED;
        } else if (LOWORD(b) > 0 && HIWORD(b) > 0) {
            fw_picture_resize(LOWORD(b), HIWORD(b));
            fw.noticed = FW_VISIBLE;
        }
        return 0;
    case WM_ERASEBKGND:
        return 1; /* we paint everything ourselves, so clearing would only flicker */
    case WM_KEYDOWN:
        if (a == VK_ESCAPE) fw.noticed = FW_CLOSED;
        return 0;
    case WM_CLOSE: /* fw_close destroys the window */
        fw.noticed = FW_CLOSED;
        return 0;
    }
    return DefWindowProcW(window, message, a, b);
}

static int open_window(void) {
    SetProcessDPIAware(); /* real pixels, not a size that Windows stretches */
    WNDCLASSW class = {0};
    class.style = CS_OWNDC;
    class.lpfnWndProc = on_message;
    class.hInstance = GetModuleHandleW(NULL);
    class.hCursor = LoadCursor(NULL, IDC_ARROW);
    class.lpszClassName = L"FeatherWallPreview";
    if (!RegisterClassW(&class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return fail_windows("prepare the window");
    fw.window = CreateWindowExW(0, class.lpszClassName, L"FeatherWall preview", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL,
                                NULL, class.hInstance, NULL);
    if (!fw.window) return fail_windows("make the window");

    fw.picture = GetDC(fw.window);
    /* A flat picture needs no depth or stencil, which saves memory. */
    PIXELFORMATDESCRIPTOR format = {0};
    format.nSize = sizeof format;
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    int index = ChoosePixelFormat(fw.picture, &format);
    if (!index || !SetPixelFormat(fw.picture, index, &format))
        return fail_windows("find a picture format for OpenGL");
    fw.context = wglCreateContext(fw.picture);
    if (!fw.context || !wglMakeCurrent(fw.picture, fw.context)) return fail_windows("start OpenGL");
    if (fw_picture_start()) return -1;

    /* Windows itself prevents tearing in a normal window. Our timer sets the pace, so the driver
     * must not wait for the screen as well: some drivers keep the processor busy while they do. */
    BOOL(WINAPI * set_interval)(int) = (BOOL(WINAPI *)(int))fw_find_gl("wglSwapIntervalEXT");
    if (set_interval) set_interval(0);

    /* The usual timer can be 15 ms late, which is half a frame. The exact one needs Windows 10. */
    fw.timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    if (!fw.timer) fw.timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    if (!fw.timer) return fail_windows("make a timer");
    ShowWindow(fw.window, SW_SHOWMAXIMIZED);
    return 0;
}

int32_t fw_open(int32_t preview) {
    if (fw.window) return fw_fail("the wallpaper is already open");
    if (!preview)
        return fw_fail("on Windows only the preview works so far. Start FeatherWall with --preview");
    if (open_window()) {
        fw_close(); /* keeps the error message */
        return -1;
    }
    return 0;
}

void fw_close(void) {
    fw_picture_stop();
    if (fw.context) {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(fw.context);
    }
    if (fw.timer) CloseHandle(fw.timer);
    if (fw.window) DestroyWindow(fw.window);
    memset(&fw, 0, sizeof fw);
}

size_t fw_describe(uint8_t *out, size_t cap) {
    if (!fw.context) return fw_copy("not open", out, cap);
    char picture[400], text[440];
    fw_picture_describe(picture, sizeof picture);
    snprintf(text, sizeof text, "Windows, %s", picture);
    return fw_copy(text, out, cap);
}

int32_t fw_show(void) {
    if (!fw.context) return fw_fail("the wallpaper is not open");
    return SwapBuffers(fw.picture) ? 0 : fail_windows("show the picture");
}

int32_t fw_wait(int64_t timeout_ns) {
    if (!fw.window) return fw_fail("the wallpaper is not open");
    if (timeout_ns != 0) {
        DWORD timers = 0;
        if (timeout_ns > 0) {
            /* Negative means "from now", in steps of 100 ns. Rounded up, so we never wake early. */
            LARGE_INTEGER due = {.QuadPart = -((timeout_ns + 99) / 100)};
            if (!SetWaitableTimer(fw.timer, &due, 0, NULL, NULL, FALSE))
                return fail_windows("set the timer");
            timers = 1;
        }
        if (MsgWaitForMultipleObjectsEx(timers, &fw.timer, INFINITE, QS_ALLINPUT,
                                        MWMO_INPUTAVAILABLE) == WAIT_FAILED)
            return fail_windows("wait for the next frame");
    }
    MSG message;
    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    int32_t noticed = fw.noticed;
    fw.noticed = FW_NOTHING;
    return noticed;
}
