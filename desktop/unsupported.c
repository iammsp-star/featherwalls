/* Windows and macOS: not written yet. Fails with a clear message. */
#include "desktop.h"
#include <string.h>

static size_t copy(const char *text, uint8_t *out, size_t cap) {
    size_t n = strlen(text);
    if (n > cap) n = cap;
    memcpy(out, text, n);
    return n;
}

int32_t fw_open(void) { return -1; }
int32_t fw_set_shader(const uint8_t *source, size_t len) { (void)source; (void)len; return -1; }
int32_t fw_wait(int64_t timeout_ns) { (void)timeout_ns; return -1; }
int32_t fw_draw(float seconds) { (void)seconds; return -1; }
size_t fw_describe(uint8_t *out, size_t cap) { return copy("unsupported system", out, cap); }
size_t fw_error(uint8_t *out, size_t cap) {
    return copy("FeatherWall does not support this operating system yet", out, cap);
}
void fw_close(void) {}
