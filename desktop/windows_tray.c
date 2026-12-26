/* Windows: the icon near the clock with its menu, starting at login, and error messages. */
#include "windows_parts.h"
#include <shellapi.h>
#include <stdio.h>
#include <string.h>

enum { MENU_NEXT = 1, MENU_PAUSE, MENU_LOGIN, MENU_QUIT };

static HICON icon;
static char login_command[1024];

/* ---- Start at login ---- */

/* Windows starts what is listed here when this user logs in. No administrator needed. */
static const char run_key[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const char run_name[] = "FeatherWall";
#define RUN_LIMIT 260 /* Windows ignores longer commands */

static int starts_at_login(void) {
    return RegGetValueA(HKEY_CURRENT_USER, run_key, run_name, RRF_RT_REG_SZ, NULL, NULL, NULL) ==
           ERROR_SUCCESS;
}

static void switch_login(void) {
    LSTATUS status;
    if (starts_at_login()) {
        status = RegDeleteKeyValueA(HKEY_CURRENT_USER, run_key, run_name);
    } else if (strlen(login_command) > RUN_LIMIT) {
        MessageBoxW(fw.control,
                    L"The path of FeatherWall or of your wallpaper file is too long for Windows to "
                    L"start it at login. Move it to a folder with a shorter path.",
                    L"FeatherWall", MB_ICONWARNING);
        return;
    } else {
        status = RegSetKeyValueA(HKEY_CURRENT_USER, run_key, run_name, REG_SZ, login_command,
                                 (DWORD)strlen(login_command) + 1);
    }
    if (status != ERROR_SUCCESS)
        MessageBoxW(fw.control, L"Windows did not allow this change.", L"FeatherWall",
                    MB_ICONWARNING);
}

/* ---- Icon ---- */

/* Dark hills under a green aurora in a round window, computed so that we need no image file. */
static HICON make_icon(void) {
    enum { SIZE = 32 };
    static DWORD pixels[SIZE * SIZE];
    static BYTE mask[SIZE * SIZE / 8]; /* unused, because the pixels have transparency */
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            int dx = 2 * x - SIZE + 1, dy = 2 * y - SIZE + 1;
            int hill = 22 + (x - 10) * (x - 10) / 40, light = 14 - (x - 20) * (x - 20) / 50;
            DWORD color = 0xFF1B2350;
            if (y <= light && y > light - 8) color = y > light - 4 ? 0xFF4BE3A0 : 0xFF7A5CD6;
            if (y >= hill) color = 0xFF0A0E22;
            pixels[y * SIZE + x] = dx * dx + dy * dy <= SIZE * SIZE ? color : 0;
        }
    }
    ICONINFO info = {.fIcon = TRUE};
    info.hbmColor = CreateBitmap(SIZE, SIZE, 1, 32, pixels);
    info.hbmMask = CreateBitmap(SIZE, SIZE, 1, 1, mask);
    HICON made = CreateIconIndirect(&info);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    return made;
}

static NOTIFYICONDATAW icon_data(void) {
    NOTIFYICONDATAW data = {.cbSize = sizeof data, .hWnd = fw.control, .uID = 1};
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = FW_TRAY_MESSAGE;
    data.hIcon = icon;
    data.uVersion = NOTIFYICON_VERSION_4;
    lstrcpyW(data.szTip, fw.paused ? L"FeatherWall (paused)" : L"FeatherWall");
    return data;
}

void fw_tray_update(void) {
    NOTIFYICONDATAW data = icon_data();
    if (fw.tray && Shell_NotifyIconW(NIM_MODIFY, &data)) return;
    fw.tray = Shell_NotifyIconW(NIM_ADD, &data);
    if (fw.tray) Shell_NotifyIconW(NIM_SETVERSION, &data);
}

void fw_tray_open(const uint8_t *login, size_t len) {
    char path[800];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
    if (n >= sizeof path) n = 0;
    snprintf(login_command, sizeof login_command, "\"%.*s\" %.*s", (int)n, path, (int)len,
             (const char *)login);
    icon = make_icon();
}

void fw_tray_close(void) {
    NOTIFYICONDATAW data = icon_data();
    if (fw.tray) Shell_NotifyIconW(NIM_DELETE, &data);
    if (icon) DestroyIcon(icon);
    fw.tray = 0;
    icon = NULL;
}

void fw_tray_menu(void) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, MENU_NEXT, L"&Next wallpaper");
    AppendMenuW(menu, MF_STRING | (fw.paused ? MF_CHECKED : 0), MENU_PAUSE, L"&Pause");
    AppendMenuW(menu, MF_STRING | (starts_at_login() ? MF_CHECKED : 0), MENU_LOGIN,
                L"&Start at login");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, MENU_QUIT, L"&Quit FeatherWall");
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(fw.control); /* otherwise a click elsewhere does not close the menu */
    int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, 0,
                                fw.control, NULL);
    PostMessageW(fw.control, WM_NULL, 0, 0); /* lets the next click open the menu again */
    DestroyMenu(menu);
    switch (chosen) {
    case MENU_NEXT:
        for (int i = 0; i < fw.count; i++) fw.screens[i].painted = 0;
        fw_notice(FW_NEXT);
        break;
    case MENU_PAUSE:
        fw.paused = !fw.paused;
        fw_notice(fw.paused ? FW_PAUSED : FW_RESUMED);
        fw_tray_update();
        break;
    case MENU_LOGIN:
        switch_login();
        break;
    case MENU_QUIT:
        fw.closed = 1;
        break;
    }
}

/* ---- Errors ---- */

void fw_alert(const uint8_t *text, size_t len) {
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) != FILE_TYPE_UNKNOWN) return;
    wchar_t wide[1024];
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)text, len > 1000 ? 1000 : (int)len, wide,
                                1023);
    wide[n] = 0;
    MessageBoxW(NULL, wide, L"FeatherWall", MB_ICONERROR | MB_SETFOREGROUND);
}
