/* A background-layer Wayland surface filled with one colour. */
#define _GNU_SOURCE
#include "layer-shell.h"
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <poll.h>
#include <unistd.h>
#include <wayland-client.h>

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct zwlr_layer_shell_v1 *shell;
static struct wl_surface *surface;
static uint32_t paint;
static int failed;

static void found(void *d, struct wl_registry *r, uint32_t id, const char *name, uint32_t v) {
    (void)d; (void)v;
    if (!strcmp(name, wl_compositor_interface.name)) compositor = wl_registry_bind(r, id, &wl_compositor_interface, 1);
    if (!strcmp(name, wl_shm_interface.name)) shm = wl_registry_bind(r, id, &wl_shm_interface, 1);
    if (!strcmp(name, zwlr_layer_shell_v1_interface.name)) shell = wl_registry_bind(r, id, &zwlr_layer_shell_v1_interface, 1);
}
static void gone(void *d, struct wl_registry *r, uint32_t id) { (void)d; (void)r; (void)id; }
static const struct wl_registry_listener registry_listener = {found, gone};

static void sized(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h) {
    (void)d;
    zwlr_layer_surface_v1_ack_configure(l, serial);
    size_t bytes = (size_t)w * h * 4;
    int fd = memfd_create("wall", MFD_CLOEXEC);
    uint32_t *pixels = MAP_FAILED;
    if (fd >= 0 && !ftruncate(fd, (off_t)bytes)) pixels = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) { failed = 1; if (fd >= 0) close(fd); return; }
    for (size_t i = 0; i < (size_t)w * h; i++) pixels[i] = paint;
    munmap(pixels, bytes);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)bytes);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, (int32_t)w, (int32_t)h, (int32_t)w * 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surface, b, 0, 0);
    wl_surface_damage(surface, 0, 0, (int32_t)w, (int32_t)h);
    wl_surface_commit(surface);
}
static void closed(void *d, struct zwlr_layer_surface_v1 *l) { (void)d; (void)l; failed = 1; }
static const struct zwlr_layer_surface_v1_listener layer_listener = {sized, closed};

int32_t wall_show(uint32_t colour, int32_t seconds) {
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) return -1;
    paint = colour;
    wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
    wl_display_roundtrip(display);
    if (!compositor || !shm || !shell) { wl_display_disconnect(display); return -2; }
    surface = wl_compositor_create_surface(compositor);
    struct zwlr_layer_surface_v1 *layer = zwlr_layer_shell_v1_get_layer_surface(
        shell, surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "featherwall");
    zwlr_layer_surface_v1_set_anchor(layer, 15); /* all four edges */
    zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
    zwlr_layer_surface_v1_add_listener(layer, &layer_listener, NULL);
    struct wl_region *nothing = wl_compositor_create_region(compositor);
    wl_surface_set_input_region(surface, nothing); /* clicks pass through */
    wl_surface_commit(surface);
    time_t end = time(NULL) + seconds;
    while (!failed && time(NULL) < end) {
        wl_display_flush(display);
        struct pollfd p = {wl_display_get_fd(display), POLLIN, 0};
        if (poll(&p, 1, 200) > 0 && wl_display_dispatch(display) < 0) failed = 1;
    }
    wl_display_disconnect(display);
    return failed ? -3 : 0;
}
