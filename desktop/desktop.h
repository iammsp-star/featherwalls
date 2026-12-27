/* The only door between FeatherWall and the operating system.
 *
 * desktop.blood calls these functions. fw_set_shader, fw_set_video, fw_finish and fw_error are
 * the same everywhere and live in picture.c, and fw_skip lives in video.c. The files of each system implement the others.
 * Functions that return int32_t give 0 for success and -1 for failure. After a failure,
 * fw_error copies out a message for the user. Blood calls all of them on one thread. */
#ifndef FEATHERWALL_DESKTOP_H
#define FEATHERWALL_DESKTOP_H
#include <stddef.h>
#include <stdint.h>

/* What fw_wait noticed. FW_REDRAW: the last frame got lost, so draw one even while paused.
 * FW_FRAME: the video has a new picture for fw_draw or fw_skip.
 * FW_RESTARTED: the graphics driver has restarted and forgot the wallpaper, so set it again.
 * FW_NEXT to FW_REDRAW and FW_RESTARTED only happen on Windows so far. */
enum {
    FW_NOTHING = 0,
    FW_COVERED = 1,
    FW_VISIBLE = 2,
    FW_CLOSED = 3,
    FW_NEXT = 4,
    FW_PAUSED = 5,
    FW_RESUMED = 6,
    FW_REDRAW = 7,
    FW_FRAME = 8,
    FW_RESTARTED = 9
};

/* Opens the wallpaper behind everything else or, if preview is not 0, in a normal window.
 * login has the options for starting FeatherWall at login, if the user asks for that. */
int32_t fw_open(int32_t preview, const uint8_t *login, size_t len);
/* Shows an error message in a window if there is no terminal to read it in. */
void fw_alert(const uint8_t *text, size_t len);
/* Compiles the shader in source (not zero-terminated) and starts using it. */
int32_t fw_set_shader(const uint8_t *source, size_t len);
/* Plays the video file at path (not zero-terminated) in an endless loop, without sound. Returns
 * when its first picture is ready. It stops while fw_wait last reported FW_COVERED. */
int32_t fw_set_video(const uint8_t *path, size_t len);
/* Drops the video's new picture. Without this or fw_draw, the video waits for us. */
int32_t fw_skip(void);
/* Sleeps until something happens or timeout_ns passes; a negative time means no limit. */
int32_t fw_wait(int64_t timeout_ns);
/* Draws one hidden frame. The shader runs at percent of the window's width and of its height,
 * and the result is stretched to fill the window. A video ignores both numbers. */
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
