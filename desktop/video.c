/* Plays MP4 and WebM files with libmpv, a video player in the form of a library.
 *
 * libmpv is loaded when the first video is shown, never before. It works on threads of its own,
 * and it calls us from them. Those calls only leave a mark and wake fw_wait, so everything
 * else, and all of Blood, stays on one thread.
 *
 * The declarations below are the small part of mpv/client.h, render.h and render_gl.h that we
 * use. They belong to version 2 of libmpv's interface, which promises not to change them.
 * scripts/test-video.sh compares them with the real headers. */
#include "picture.h"
#include "video_mpv.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#define DECLARE(result, name, arguments) static result(*p_##name) arguments;
MPV_FUNCTIONS(DECLARE)

static struct {
    mpv_handle *player;
    mpv_render_context *picture; /* its way into our OpenGL */
    int paused;
    char about[160];
} video;

static int loaded; /* libmpv itself, which stays loaded until the program ends */
static int marked; /* libmpv has something for us. Used by several threads */

/* ---- Loading ---- */

#ifdef _WIN32
/* Only from the folder of featherwall.exe, so no other program can slip us a wrong one. */
static void *open_library(void) {
    wchar_t path[1024];
    DWORD n = GetModuleFileNameW(NULL, path, 1000);
    if (!n || n >= 1000) return NULL;
    while (n && path[n - 1] != L'\\') n--;
    lstrcpyW(path + n, L"libmpv-2.dll");
    return (void *)LoadLibraryExW(path, NULL,
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}
static void *find(void *library, const char *name) {
    return (void *)GetProcAddress((HMODULE)library, name);
}
static int library_problem(void) {
    DWORD error = GetLastError();
    if (error == ERROR_MOD_NOT_FOUND)
        return fw_fail("to show videos, put libmpv-2.dll in the folder of featherwall.exe");
    return fw_fail("libmpv-2.dll could not be loaded (error %lu)", error);
}
#else
static void *open_library(void) { return dlopen("libmpv.so.2", RTLD_NOW | RTLD_LOCAL); }
static void *find(void *library, const char *name) { return dlsym(library, name); }
static int library_problem(void) {
    return fw_fail("to show videos, install libmpv 2 (%s)", dlerror());
}
#endif

static int load_library(void) {
    if (loaded) return 0;
    void *library = open_library();
    if (!library) return library_problem();
#define FIND(result, name, arguments)                                                      \
    if (!(p_##name = (result(*) arguments)find(library, #name)))                           \
        return fw_fail("this libmpv cannot be used: it has no %s", #name);
    MPV_FUNCTIONS(FIND)
    unsigned long version = p_mpv_client_api_version();
    if (version >> 16 != 2)
        return fw_fail("version 2 of libmpv is needed, but this is %lu", version >> 16);
    loaded = 1;
    return 0;
}

/* ---- Called by libmpv ---- */

/* On any thread, even while libmpv holds its locks, so nothing here may call libmpv. */
static void on_news(void *unused) {
    (void)unused;
    if (!__atomic_exchange_n(&marked, 1, __ATOMIC_ACQ_REL)) fw_wake();
}

static void *find_gl(void *unused, const char *name) {
    (void)unused;
    return fw_find_gl(name);
}

/* ---- Start and stop ---- */

/* The first group must work, or the player would not do what FeatherWall promises. The others
 * only save memory or power, and some versions of libmpv may not know them. */
static const struct {
    int needed;
    const char *name, *value;
} options[] = {
    {1, "vo", "libmpv"},         /* draw into our window, never open one */
    {1, "audio", "no"},          /* neither decoded nor played */
    {1, "sub", "no"},            /* no subtitles */
    {1, "loop-file", "inf"},
    {1, "hwdec", "auto-copy-safe"},
    {1, "config", "no"},         /* ignore the settings of an installed mpv */
    {1, "load-scripts", "no"},
    {1, "ytdl", "no"},           /* never start another program */
    {1, "access-references", "no"}, /* a video must not open other files or the network */
    {1, "demuxer-max-bytes", "4MiB"},
    {1, "demuxer-max-back-bytes", "0"},
    {1, "panscan", "1"},         /* fill the screen and cut off what is too wide or too high */
    {0, "cache", "no"},
    {0, "vd-lavc-threads", "2"}, /* each thread keeps pictures in memory */
    {0, "vd-lavc-dr", "no"},
    {0, "audio-file-auto", "no"},
    {0, "sub-auto", "no"},
    {0, "cover-art-auto", "no"},
    {0, "osd-level", "0"},
    {0, "osc", "no"},
    {0, "input-default-bindings", "no"},
    {0, "video-timing-offset", "0"}, /* we show a frame as soon as we get it */
    {0, "scale", "bilinear"},    /* the cheapest way to stretch a picture */
    {0, "dscale", "bilinear"},
    {0, "cscale", "bilinear"},
    {0, "correct-downscaling", "no"},
    {0, "linear-downscaling", "no"},
    {0, "sigmoid-upscaling", "no"},
    {0, "dither-depth", "no"},
    {0, "deband", "no"},
    {0, "hdr-compute-peak", "no"},
};

static int fail_mpv(const char *doing, int error) {
    return fw_fail("the video could not be shown: %s (%s)", doing, p_mpv_error_string(error));
}

static int make_player(int paused) {
    video.player = p_mpv_create();
    if (!video.player) return fw_fail("libmpv could not start");
    for (size_t i = 0; i < sizeof options / sizeof *options; i++) {
        int error = p_mpv_set_option_string(video.player, options[i].name, options[i].value);
        if (error < 0 && options[i].needed) return fail_mpv(options[i].name, error);
    }
    p_mpv_set_option_string(video.player, "pause", paused ? "yes" : "no");
    video.paused = paused;
    int error = p_mpv_initialize(video.player);
    if (error < 0) return fail_mpv("starting the player", error);
    p_mpv_set_wakeup_callback(video.player, on_news, NULL);

    mpv_opengl_init_params gl = {find_gl, NULL};
    mpv_render_param parameters[] = {{MPV_RENDER_PARAM_API_TYPE, "opengl"},
                                     {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
                                     {MPV_RENDER_PARAM_INVALID, NULL}};
    error = p_mpv_render_context_create(&video.picture, video.player, parameters);
    if (error < 0) return fail_mpv("starting OpenGL", error);
    p_mpv_render_context_set_update_callback(video.picture, on_news, NULL);
    return 0;
}

/* Handles what libmpv has to say. Returns 1 when the video has started, 0 if there is nothing
 * new and -1 if it cannot go on. Waits up to limit seconds for the next event. */
static int listen(double limit) {
    for (;;) {
        const mpv_event *event = p_mpv_wait_event(video.player, limit);
        if (event->event_id == MPV_EVENT_NONE) return 0;
        if (event->event_id == MPV_EVENT_PLAYBACK_RESTART) return 1;
        if (event->event_id == MPV_EVENT_SHUTDOWN) return fw_fail("the video player has stopped");
        if (event->event_id == MPV_EVENT_END_FILE) {
            const mpv_event_end_file *end = event->data;
            if (end->reason == MPV_END_FILE_REASON_ERROR)
                return fail_mpv("the file is damaged or of an unknown kind", end->error);
            return fw_fail("the video ended unexpectedly");
        }
    }
}

static void copy_property(const char *name, char *out, size_t cap) {
    char *text = p_mpv_get_property_string(video.player, name);
    snprintf(out, cap, "%s", text ? text : "?");
    p_mpv_free(text); /* accepts NULL */
}

int fw_video_start(const char *path, int paused) {
    fw_video_stop();
    if (load_library()) return -1;
    if (make_player(paused)) return -1;
    const char *command[] = {"loadfile", path, NULL};
    int error = p_mpv_command(video.player, command);
    if (error < 0) return fail_mpv("opening the file", error);
    /* Wait for the first picture, so that a bad file fails now and not later. */
    int started = 0;
    for (int tries = 0; tries < 10 && !started; tries++) started = listen(1.0);
    if (started < 0) return -1;
    if (!started) return fw_fail("the video did not start within ten seconds");

    char codec[80], decoder[40];
    copy_property("video-format", codec, sizeof codec);
    copy_property("hwdec-current", decoder, sizeof decoder);
    int hardware = strcmp(decoder, "no") && strcmp(decoder, "?") && *decoder;
    snprintf(video.about, sizeof video.about, "%s video decoded by %s%s", codec,
             hardware ? "the graphics card with " : "the processor", hardware ? decoder : "");
    on_news(NULL); /* the first picture may already be waiting */
    return 0;
}

void fw_video_stop(void) {
    if (video.picture) {
        p_mpv_render_context_set_update_callback(video.picture, NULL, NULL);
        p_mpv_render_context_free(video.picture);
    }
    /* Ends libmpv's threads and waits for them. */
    if (video.player) p_mpv_terminate_destroy(video.player);
    memset(&video, 0, sizeof video);
    __atomic_store_n(&marked, 0, __ATOMIC_RELEASE);
}

const char *fw_video_describe(void) { return video.about; }

/* ---- Playing ---- */

int fw_video_check(void) {
    if (!video.picture || !__atomic_exchange_n(&marked, 0, __ATOMIC_ACQ_REL)) return 0;
    if (listen(0) < 0) return -1;
    return p_mpv_render_context_update(video.picture) & MPV_RENDER_UPDATE_FRAME ? 1 : 0;
}

/* A paused player stops decoding as soon as its few buffers are full. */
void fw_video_pause(int paused) {
    if (!video.player || paused == video.paused) return;
    video.paused = paused;
    p_mpv_set_property_string(video.player, "pause", paused ? "yes" : "no");
}

static int render(int width, int height, int skip) {
    mpv_opengl_fbo window = {0, width, height, 0};
    int yes = 1, no = 0;
    mpv_render_param parameters[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &window},
                                     {MPV_RENDER_PARAM_FLIP_Y, &yes},
                                     {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &no},
                                     {MPV_RENDER_PARAM_SKIP_RENDERING, &skip},
                                     {MPV_RENDER_PARAM_INVALID, NULL}};
    int error = p_mpv_render_context_render(video.picture, parameters);
    return error < 0 ? fail_mpv("drawing", error) : 0;
}

int fw_video_draw(int width, int height) { return render(width, height, 0); }

int32_t fw_skip(void) { return video.picture ? render(1, 1, 1) : 0; }
