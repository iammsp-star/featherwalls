/* The part of libmpv's interface that video.c uses, so that building FeatherWall needs no mpv
 * files. Names and values are those of mpv/client.h, mpv/render.h and mpv/render_gl.h. */
#ifndef FEATHERWALL_VIDEO_MPV_H
#define FEATHERWALL_VIDEO_MPV_H
#include <stdint.h>

typedef struct mpv_handle mpv_handle;
typedef struct mpv_render_context mpv_render_context;

enum {
    MPV_EVENT_NONE = 0,
    MPV_EVENT_SHUTDOWN = 1,
    MPV_EVENT_END_FILE = 7,
    MPV_EVENT_PLAYBACK_RESTART = 21
};
enum { MPV_END_FILE_REASON_ERROR = 4 };
enum {
    MPV_RENDER_PARAM_INVALID = 0,
    MPV_RENDER_PARAM_API_TYPE = 1,
    MPV_RENDER_PARAM_OPENGL_INIT_PARAMS = 2,
    MPV_RENDER_PARAM_OPENGL_FBO = 3,
    MPV_RENDER_PARAM_FLIP_Y = 4,
    MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME = 12,
    MPV_RENDER_PARAM_SKIP_RENDERING = 13
};
enum { MPV_RENDER_UPDATE_FRAME = 1 };

typedef struct mpv_event {
    int event_id;
    int error;
    uint64_t reply_userdata;
    void *data;
} mpv_event;

/* Only the beginning, which is all we read. */
typedef struct mpv_event_end_file {
    int reason;
    int error;
} mpv_event_end_file;

typedef struct mpv_render_param {
    int type;
    void *data;
} mpv_render_param;

typedef struct mpv_opengl_init_params {
    void *(*get_proc_address)(void *context, const char *name);
    void *get_proc_address_ctx;
} mpv_opengl_init_params;

typedef struct mpv_opengl_fbo {
    int fbo, w, h, internal_format;
} mpv_opengl_fbo;

/* X(result, name, arguments) */
#define MPV_FUNCTIONS(X)                                                                   \
    X(unsigned long, mpv_client_api_version, (void))                                       \
    X(const char *, mpv_error_string, (int))                                               \
    X(void, mpv_free, (void *))                                                            \
    X(mpv_handle *, mpv_create, (void))                                                    \
    X(int, mpv_initialize, (mpv_handle *))                                                 \
    X(void, mpv_terminate_destroy, (mpv_handle *))                                         \
    X(int, mpv_set_option_string, (mpv_handle *, const char *, const char *))              \
    X(int, mpv_set_property_string, (mpv_handle *, const char *, const char *))            \
    X(char *, mpv_get_property_string, (mpv_handle *, const char *))                       \
    X(int, mpv_command, (mpv_handle *, const char **))                                     \
    X(mpv_event *, mpv_wait_event, (mpv_handle *, double))                                 \
    X(void, mpv_set_wakeup_callback, (mpv_handle *, void (*)(void *), void *))             \
    X(int, mpv_render_context_create,                                                      \
      (mpv_render_context **, mpv_handle *, mpv_render_param *))                           \
    X(void, mpv_render_context_set_update_callback,                                        \
      (mpv_render_context *, void (*)(void *), void *))                                    \
    X(uint64_t, mpv_render_context_update, (mpv_render_context *))                         \
    X(int, mpv_render_context_render, (mpv_render_context *, mpv_render_param *))          \
    X(void, mpv_render_context_free, (mpv_render_context *))
#endif
