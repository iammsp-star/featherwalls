/* What picture.c, video.c and the system files share. Blood never calls these. */
#ifndef FEATHERWALL_PICTURE_H
#define FEATHERWALL_PICTURE_H
#include "desktop.h"

/* From the system files. The address of an OpenGL function, or NULL. */
void *fw_find_gl(const char *name);
/* Makes fw_wait return soon. May be called on any thread. */
void fw_wake(void);
/* Whether nobody can see the wallpaper or the user paused it. */
int fw_is_still(void);

/* From picture.c. Call start once an OpenGL context is current, and stop before it goes away. */
int fw_picture_start(void);
void fw_picture_resize(int width, int height);
int fw_picture_draw(float seconds, int32_t percent);
void fw_picture_stop(void);
/* Writes text such as "OpenGL 4.6 on Some Card". */
void fw_picture_describe(char *out, size_t cap);

/* From video.c. Only picture.c starts, draws and stops videos. All of them do nothing or return
 * 0 without a video, except start and draw. */
int fw_video_start(const char *path, int paused);
int fw_video_draw(int width, int height);
void fw_video_stop(void);
/* 1 if the video has a new picture, -1 if it cannot go on. Asks only after fw_wake. */
int fw_video_check(void);
void fw_video_pause(int paused);
/* Such as "h264 video decoded by the processor", or "". */
const char *fw_video_describe(void);

/* Keeps a message for fw_error and returns -1. */
int fw_fail(const char *format, ...);
size_t fw_copy(const char *text, uint8_t *out, size_t cap);
#endif
