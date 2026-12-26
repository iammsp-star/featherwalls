/* What picture.c and the system files share. Blood never calls these. */
#ifndef FEATHERWALL_PICTURE_H
#define FEATHERWALL_PICTURE_H
#include "desktop.h"

/* From the system file: the address of an OpenGL function, or NULL. */
void *fw_find_gl(const char *name);

/* From picture.c. Call start once an OpenGL context is current, and stop before it goes away. */
int fw_picture_start(void);
void fw_picture_resize(int width, int height);
int fw_picture_draw(float seconds, int32_t percent);
void fw_picture_stop(void);
/* Writes text such as "OpenGL 4.6 on Some Card". */
void fw_picture_describe(char *out, size_t cap);

/* Keeps a message for fw_error and returns -1. */
int fw_fail(const char *format, ...);
size_t fw_copy(const char *text, uint8_t *out, size_t cap);
#endif
