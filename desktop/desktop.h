/* The only door between FeatherWall and the operating system.
 *
 * desktop.blood calls these functions; each system has one .c file that implements them.
 * Functions that return int32_t give 0 for success and -1 for failure. After a failure,
 * fw_error copies out a message for the user. Everything runs on one thread. */
#ifndef FEATHERWALL_DESKTOP_H
#define FEATHERWALL_DESKTOP_H
#include <stddef.h>
#include <stdint.h>

/* What fw_wait noticed. */
enum { FW_NOTHING = 0, FW_COVERED = 1, FW_VISIBLE = 2 };

int32_t fw_open(void);
/* Compiles the shader in source (not zero-terminated) and starts using it. */
int32_t fw_set_shader(const uint8_t *source, size_t len);
/* Sleeps until something happens or timeout_ns passes; a negative time means no limit. */
int32_t fw_wait(int64_t timeout_ns);
int32_t fw_draw(float seconds);
/* Both copy text into out, never more than cap bytes, and return how many were copied. */
size_t fw_describe(uint8_t *out, size_t cap);
size_t fw_error(uint8_t *out, size_t cap);
/* Safe to call at any time, even if fw_open failed. */
void fw_close(void);
#endif
