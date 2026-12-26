/* macOS: not written yet. Fails with a clear message. */
#include "desktop.h"
#include <string.h>

static size_t copy(const char *text, uint8_t *out, size_t cap) {
    size_t n = strlen(text);
    if (n > cap) n = cap;
    memcpy(out, text, n);
    return n;
}

int32_t fw_open(int32_t preview, const uint8_t *login, size_t len) {
    (void)preview; (void)login; (void)len;
    return -1;
}
void fw_alert(const uint8_t *text, size_t len) { (void)text; (void)len; }
int32_t fw_set_shader(const uint8_t *source, size_t len) { (void)source; (void)len; return -1; }
int32_t fw_set_video(const uint8_t *path, size_t len) { (void)path; (void)len; return -1; }
int32_t fw_skip(void) { return -1; }
int32_t fw_wait(int64_t timeout_ns) { (void)timeout_ns; return -1; }
int32_t fw_draw(float seconds, int32_t percent) { (void)seconds; (void)percent; return -1; }
void fw_finish(void) {}
int32_t fw_show(void) { return -1; }
size_t fw_describe(uint8_t *out, size_t cap) { return copy("unsupported system", out, cap); }
size_t fw_error(uint8_t *out, size_t cap) {
    return copy("FeatherWall does not support this operating system yet", out, cap);
}
void fw_close(void) {}
