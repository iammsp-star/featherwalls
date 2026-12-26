/* The only door between FeatherWall and the operating system.
 *
 * desktop.blood calls these functions. fw_set_shader, fw_finish and fw_error are the same
 * everywhere and live in picture.c. The files of each system implement the others.
 * Functions that return int32_t give 0 for success and -1 for failure. After a failure,
 * fw_error copies out a message for the user. Everything runs on one thread. */
#ifndef FEATHERWALL_DESKTOP_H
#define FEATHERWALL_DESKTOP_H
#include <stddef.h>
#include <stdint.h>

/* What fw_wait noticed. FW_REDRAW: the last frame got lost, so draw one even while paused.
 * The last four only happen on Windows so far. */
enum {
    FW_NOTHING = 0,
    FW_COVERED = 1,
    FW_VISIBLE = 2,
    FW_CLOSED = 3,
    FW_NEXT = 4,
    FW_PAUSED = 5,
    FW_RESUMED = 6,
    FW_REDRAW = 7
};

/* Opens the wallpaper behind everything else or, if preview is not 0, in a normal window.
 * login has the options for starting FeatherWall at login, if the user asks for that. */
int32_t fw_open(int32_t preview, const uint8_t *login, size_t len);
/* Shows an error message in a window if there is no terminal to read it in. */
void fw_alert(const uint8_t *text, size_t len);
/* Compiles the shader in source (not zero-terminated) and starts using it. */
int32_t fw_set_shader(const uint8_t *source, size_t len);
/* Sleeps until something happens or timeout_ns passes; a negative time means no limit. */
int32_t fw_wait(int64_t timeout_ns);
/* Draws one hidden frame. The shader runs at percent of the window's width and of its height,
 * and the result is stretched to fill the window. */
int32_t fw_draw(float seconds, int32_t percent);
/* Waits until the graphics card has finished drawing. Only needed to measure it. */
void fw_finish(void);
/* Shows the frame that fw_draw made. */
int32_t fw_show(void);
/* Both copy text into out, never more than cap bytes, and return how many were copied. */
size_t fw_describe(uint8_t *out, size_t cap);
size_t fw_error(uint8_t *out, size_t cap);
/* Safe to call at any time, even if fw_open failed. */
void fw_close(void);
#endif
