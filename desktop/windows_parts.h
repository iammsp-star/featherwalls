/* What the three Windows files share. Blood never calls these. */
#ifndef FEATHERWALL_WINDOWS_PARTS_H
#define FEATHERWALL_WINDOWS_PARTS_H
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include "picture.h"

#define FW_MAX_SCREENS 16
#define FW_TRAY_MESSAGE (WM_APP + 1)

/* The window that shows the wallpaper on one monitor, or the preview window. */
struct fw_screen {
    HWND window; /* NULL while there is none */
    HDC picture;
    RECT area;   /* the whole monitor, in pixels of the whole desktop */
    RECT work;   /* the same without the taskbar */
    int covered; /* other windows hide it, so it need not be drawn */
    int painted; /* it shows the current wallpaper */
    int drawn;   /* a new frame waits to be shown */
};

/* Reasons why nobody can see the screen. */
enum { FW_SUSPENDED = 1, FW_DISPLAY_OFF = 2, FW_LOCKED = 4 };

struct fw_windows {
    int preview;
    HWND control;    /* never visible: gets the messages from Windows and from our tray icon */
    HDC picture;     /* of the control window, which keeps OpenGL alive while screens come and go */
    HGLRC context;
    int lost;        /* the graphics driver has restarted, so nothing can be drawn */
    HANDLE timer;    /* for the next frame */
    HANDLE only_one; /* exists while a wallpaper runs */
    struct fw_screen screens[FW_MAX_SCREENS];
    int count;
    int tray;        /* our icon is near the clock */
    int unseen;      /* FW_SUSPENDED and so on */
    int recheck;     /* look at monitors and covering windows again */
    int troubles;    /* failures in a row */
    int hidden;      /* what fw_wait last reported */
    int paused;      /* by the user */
    int menu;        /* the user asked for the menu */
    int closed;
    unsigned notices; /* bit n is set if fw_wait still has to report n */
};
extern struct fw_windows fw;

int fw_fail_windows(const char *doing);
void fw_notice(int32_t what);
/* Makes every screen draw once more, even if it is paused or covered. */
void fw_repaint(void);
/* Gives a window the picture format for OpenGL. */
int fw_prepare_picture(HDC picture);
int fw_use(HDC picture);

/* windows_screens.c */
/* Makes the screens match the monitors, and finds out which ones are covered. */
int fw_screens_check(void);
void fw_screen_close(struct fw_screen *screen);
/* Closes all of them and lets Windows' own wallpaper show again. */
void fw_screens_close(void);

/* windows_tray.c */
void fw_tray_open(const uint8_t *login, size_t len);
void fw_tray_update(void); /* adds the icon or changes its text */
void fw_tray_menu(void);
void fw_tray_close(void);
#endif
