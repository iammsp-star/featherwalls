/* Linux X11: a click-through "desktop" window or a normal preview window, for OpenGL 2.1.
 *
 * Every library is loaded while running, not linked, so a computer without a graphics
 * driver gets an error message instead of a program that refuses to start. */
#define _GNU_SOURCE
#include "picture.h"
#include <GL/glx.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

/* ---- Functions we load. X(name) makes a pointer called p_name of the right type. ---- */

#define X11_FUNCTIONS(X)                                                                   \
    X(XOpenDisplay) X(XCloseDisplay) X(XSetErrorHandler) X(XSync) X(XInternAtom)           \
    X(XCreateColormap) X(XFreeColormap) X(XCreateWindow) X(XDestroyWindow) X(XMapWindow)   \
    X(XLowerWindow) X(XMoveResizeWindow) X(XStoreName) X(XChangeProperty) X(XSelectInput)  \
    X(XPending) X(XNextEvent) X(XFree) X(XSetWMProtocols) X(XLookupKeysym)
#define GLX_FUNCTIONS(X)                                                                   \
    X(glXQueryExtension) X(glXChooseVisual) X(glXCreateContext) X(glXDestroyContext)       \
    X(glXMakeCurrent) X(glXSwapBuffers) X(glXQueryExtensionsString)                        \
    X(glXGetProcAddressARB)
#define DECLARE(name) static __typeof__(name) *p_##name;
X11_FUNCTIONS(DECLARE)
GLX_FUNCTIONS(DECLARE)

/* ---- State ---- */

static struct {
    Display *display;
    Window root, window;
    Colormap colormap;
    GLXContext context;
    Atom delete_window; /* what the window manager sends for the close button */
    int preview;
    int covered;
} fw;
static int waker = -1; /* for fw_wake. Stays open, because other threads use it */

static int last_x_error;

/* ---- Loading ---- */

static int load_libraries(void) {
    void *x11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!x11) return fw_fail("the X11 library is missing (%s)", dlerror());
    void *gl = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!gl) return fw_fail("no OpenGL driver is installed (%s)", dlerror());
    /* Never unloaded: drivers often leave exit handlers inside these libraries. */
#define FROM(lib, name)                                                                    \
    if (!(p_##name = (__typeof__(p_##name))dlsym(lib, #name)))                             \
        return fw_fail("a system library is too old: it has no %s", #name);
#define FROM_X11(name) FROM(x11, name)
#define FROM_GL(name) FROM(gl, name)
    X11_FUNCTIONS(FROM_X11)
    GLX_FUNCTIONS(FROM_GL)
    return 0;
}

void *fw_find_gl(const char *name) {
    return (void *)p_glXGetProcAddressARB((const GLubyte *)name);
}

void fw_wake(void) {
    const uint64_t one = 1;
    if (write(waker, &one, sizeof one) < 0) return; /* already full, so fw_wait wakes anyway */
}

int fw_is_still(void) { return fw.covered; }

/* ---- Window ---- */

/* Replaces Xlib's own handler, which would end the program. */
static int on_x_error(Display *display, XErrorEvent *event) {
    (void)display;
    last_x_error = event->error_code;
    return 0;
}

/* Waits until the X server has done everything, then reports any refusal. */
static int check_x(const char *doing) {
    p_XSync(fw.display, False);
    int code = last_x_error;
    last_x_error = 0;
    return code ? fw_fail("the X11 server refused %s (error %d)", doing, code) : 0;
}

static Atom atom(const char *name) { return p_XInternAtom(fw.display, name, False); }

static void set_property(const char *name, Atom type, const long *values, int count) {
    p_XChangeProperty(fw.display, fw.window, atom(name), type, 32, PropModeReplace,
                      (const unsigned char *)values, count);
}

/* Asks the window manager to keep us at the bottom, on every workspace. */
static void set_desktop_hints(void) {
    long type[] = {(long)atom("_NET_WM_WINDOW_TYPE_DESKTOP")};
    long state[] = {(long)atom("_NET_WM_STATE_BELOW"), (long)atom("_NET_WM_STATE_STICKY"),
                    (long)atom("_NET_WM_STATE_SKIP_TASKBAR"),
                    (long)atom("_NET_WM_STATE_SKIP_PAGER")};
    long every_workspace[] = {0xFFFFFFFFL};
    set_property("_NET_WM_WINDOW_TYPE", XA_ATOM, type, 1);
    set_property("_NET_WM_STATE", XA_ATOM, state, 4);
    set_property("_NET_WM_DESKTOP", XA_CARDINAL, every_workspace, 1);
    p_XStoreName(fw.display, fw.window, "FeatherWall");
}

/* A normal window that starts maximized. */
static void set_preview_hints(void) {
    long state[] = {(long)atom("_NET_WM_STATE_MAXIMIZED_VERT"),
                    (long)atom("_NET_WM_STATE_MAXIMIZED_HORZ")};
    set_property("_NET_WM_STATE", XA_ATOM, state, 2);
    fw.delete_window = atom("WM_DELETE_WINDOW");
    p_XSetWMProtocols(fw.display, fw.window, &fw.delete_window, 1);
    p_XStoreName(fw.display, fw.window, "FeatherWall preview");
}

/* Lets clicks reach the desktop. Optional: without XFixes 2 the wallpaper still works. */
static void make_click_through(void) {
    void *lib = dlopen("libXfixes.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
    int (*query)(Display *, int *, int *) =
        (int (*)(Display *, int *, int *))dlsym(lib, "XFixesQueryExtension");
    int (*query_version)(Display *, int *, int *) =
        (int (*)(Display *, int *, int *))dlsym(lib, "XFixesQueryVersion");
    XID (*create)(Display *, XRectangle *, int) =
        (XID(*)(Display *, XRectangle *, int))dlsym(lib, "XFixesCreateRegion");
    void (*set_shape)(Display *, Window, int, int, int, XID) =
        (void (*)(Display *, Window, int, int, int, XID))dlsym(lib, "XFixesSetWindowShapeRegion");
    void (*destroy)(Display *, XID) =
        (void (*)(Display *, XID))dlsym(lib, "XFixesDestroyRegion");
    if (!query || !query_version || !create || !set_shape || !destroy) return;
    int a = 0, b = 0;
    if (!query(fw.display, &a, &b)) return;
    int major = 2, minor = 0;
    if (!query_version(fw.display, &major, &minor) || major < 2) return;
    const int shape_input = 2; /* ShapeInput in X11/extensions/shapeconst.h */
    XID nothing = create(fw.display, NULL, 0);
    set_shape(fw.display, fw.window, shape_input, 0, 0, nothing);
    destroy(fw.display, nothing);
}

/* Avoids tearing, if the driver can. */
static void wait_for_screen_refresh(void) {
    const char *list = p_glXQueryExtensionsString(fw.display, DefaultScreen(fw.display));
    if (!list) return;
    if (strstr(list, "GLX_MESA_swap_control")) {
        PFNGLXSWAPINTERVALMESAPROC set = (PFNGLXSWAPINTERVALMESAPROC)p_glXGetProcAddressARB(
            (const GLubyte *)"glXSwapIntervalMESA");
        if (set) set(1);
    } else if (strstr(list, "GLX_EXT_swap_control")) {
        PFNGLXSWAPINTERVALEXTPROC set = (PFNGLXSWAPINTERVALEXTPROC)p_glXGetProcAddressARB(
            (const GLubyte *)"glXSwapIntervalEXT");
        if (set) set(fw.display, fw.window, 1);
    }
}

static int open_window(void) {
    int screen = DefaultScreen(fw.display), a = 0, b = 0;
    fw.root = RootWindow(fw.display, screen);
    int width = DisplayWidth(fw.display, screen), height = DisplayHeight(fw.display, screen);
    if (fw.preview) { /* the size after un-maximizing */
        width = width * 3 / 4;
        height = height * 3 / 4;
    }
    if (!p_glXQueryExtension(fw.display, &a, &b))
        return fw_fail("this X11 server cannot show OpenGL (it has no GLX)");

    /* A flat picture needs no depth, stencil or alpha, which saves memory. */
    int wanted[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 5, GLX_GREEN_SIZE, 5,
                    GLX_BLUE_SIZE, 5, None};
    XVisualInfo *visual = p_glXChooseVisual(fw.display, screen, wanted);
    if (!visual) return fw_fail("the graphics driver offers no usable picture format");
    XSetWindowAttributes attributes = {0};
    attributes.colormap = fw.colormap =
        p_XCreateColormap(fw.display, fw.root, visual->visual, AllocNone);
    attributes.event_mask = StructureNotifyMask | VisibilityChangeMask;
    if (fw.preview) attributes.event_mask |= KeyPressMask;
    fw.window = p_XCreateWindow(fw.display, fw.root, 0, 0, (unsigned)width,
                                (unsigned)height, 0, visual->depth, InputOutput,
                                visual->visual,
                                CWColormap | CWBorderPixel | CWBackPixel | CWEventMask,
                                &attributes);
    fw.context = p_glXCreateContext(fw.display, visual, NULL, True);
    p_XFree(visual);
    if (check_x("to create the wallpaper window")) return -1;
    if (!fw.context) return fw_fail("the graphics driver could not start OpenGL");
    if (fw.preview) {
        set_preview_hints();
    } else {
        set_desktop_hints();
        make_click_through();
    }
    if (!p_glXMakeCurrent(fw.display, fw.window, fw.context))
        return fw_fail("the graphics driver could not draw to the window");
    if (check_x("to start OpenGL") || fw_picture_start()) return -1;
    fw_picture_resize(width, height);
    wait_for_screen_refresh();

    /* The root window tells us when the screen changes size. */
    p_XSelectInput(fw.display, fw.root, StructureNotifyMask);
    p_XMapWindow(fw.display, fw.window);
    if (!fw.preview) p_XLowerWindow(fw.display, fw.window);
    return check_x("to show the wallpaper window");
}

static int is_set(const char *name) {
    const char *value = getenv(name);
    return value && *value;
}

int32_t fw_open(int32_t preview, const uint8_t *login, size_t len) {
    (void)login, (void)len; /* starting at login is not written yet */
    if (fw.display) return fw_fail("the wallpaper is already open");
    if (is_set("WAYLAND_DISPLAY"))
        return fw_fail("Wayland is not supported yet. For now, log in to an X11 session");
    if (!is_set("DISPLAY")) return fw_fail("no graphical desktop was found (DISPLAY is not set)");
    if (load_libraries()) return -1;
    if (waker < 0) {
        /* Not below 3: those numbers are for input and output, even if they are closed now. */
        int first = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        waker = fcntl(first, F_DUPFD_CLOEXEC, 3);
        if (first >= 0) close(first);
    }
    if (waker < 0) return fw_fail("the system has no eventfd (%s)", strerror(errno));
    fw.display = p_XOpenDisplay(NULL);
    if (!fw.display) return fw_fail("cannot connect to the X11 display \"%s\"", getenv("DISPLAY"));
    fw.preview = preview != 0;
    last_x_error = 0;
    p_XSetErrorHandler(on_x_error);
    if (open_window()) {
        fw_close(); /* keeps the error message */
        return -1;
    }
    return 0;
}

void fw_close(void) {
    if (!fw.display) return;
    if (fw.context) {
        fw_picture_stop();
        p_glXMakeCurrent(fw.display, None, NULL);
        p_glXDestroyContext(fw.display, fw.context);
    }
    if (fw.window) p_XDestroyWindow(fw.display, fw.window);
    if (fw.colormap) p_XFreeColormap(fw.display, fw.colormap);
    p_XCloseDisplay(fw.display);
    memset(&fw, 0, sizeof fw);
}

size_t fw_describe(uint8_t *out, size_t cap) {
    if (!fw.context) return fw_copy("not open", out, cap);
    char picture[400], text[440];
    fw_picture_describe(picture, sizeof picture);
    int screen = DefaultScreen(fw.display);
    snprintf(text, sizeof text, "Linux X11, %dx%d, %s", DisplayWidth(fw.display, screen),
             DisplayHeight(fw.display, screen), picture);
    return fw_copy(text, out, cap);
}

int32_t fw_draw(float seconds, int32_t percent) { return fw_picture_draw(seconds, percent); }

/* Errors also go to the terminal, which is enough here. */
void fw_alert(const uint8_t *text, size_t len) { (void)text, (void)len; }

int32_t fw_show(void) {
    if (!fw.context) return fw_fail("the wallpaper is not open");
    p_glXSwapBuffers(fw.display, fw.window);
    return 0;
}

/* ---- Events ---- */

int32_t fw_wait(int64_t timeout_ns) {
    if (!fw.display) return fw_fail("the wallpaper is not open");
    if (p_XPending(fw.display) == 0) {
        struct pollfd from[] = {{.fd = ConnectionNumber(fw.display), .events = POLLIN},
                                {.fd = waker, .events = POLLIN}};
        struct timespec limit = {.tv_sec = (time_t)(timeout_ns / 1000000000),
                                 .tv_nsec = (long)(timeout_ns % 1000000000)};
        if (ppoll(from, 2, timeout_ns < 0 ? NULL : &limit, NULL) < 0 && errno != EINTR)
            return fw_fail("waiting for the desktop failed (%s)", strerror(errno));
    }
    int32_t noticed = FW_NOTHING;
    while (p_XPending(fw.display) > 0) {
        XEvent event;
        p_XNextEvent(fw.display, &event);
        if (event.type == VisibilityNotify) {
            noticed = event.xvisibility.state == VisibilityFullyObscured ? FW_COVERED : FW_VISIBLE;
        } else if (event.type == ConfigureNotify) {
            int width = event.xconfigure.width, height = event.xconfigure.height;
            if (width < 1 || height < 1) continue;
            if (event.xconfigure.window == fw.root) {
                if (fw.preview) continue; /* the window manager decides */
                p_XMoveResizeWindow(fw.display, fw.window, 0, 0, (unsigned)width,
                                    (unsigned)height);
            } else if (event.xconfigure.window == fw.window) {
                fw_picture_resize(width, height);
            }
        } else if (event.type == UnmapNotify && event.xunmap.window == fw.window) {
            noticed = FW_COVERED; /* minimized */
        } else if (event.type == MapNotify && event.xmap.window == fw.window) {
            noticed = FW_VISIBLE;
        } else if (event.type == ClientMessage && fw.preview &&
                   (Atom)event.xclient.data.l[0] == fw.delete_window) {
            return FW_CLOSED;
        } else if (event.type == KeyPress && p_XLookupKeysym(&event.xkey, 0) == XK_Escape) {
            return FW_CLOSED;
        } else if (event.type == DestroyNotify && event.xdestroywindow.window == fw.window) {
            fw.window = None;
            return fw_fail("the wallpaper window was closed by another program");
        }
    }
    if (noticed) {
        fw.covered = noticed == FW_COVERED;
        fw_video_pause(fw.covered);
        return noticed; /* fw_wake still counts, so the video's news comes next */
    }
    uint64_t ignored;
    if (read(waker, &ignored, sizeof ignored) < 0 && errno != EAGAIN)
        return fw_fail("waiting for the video failed (%s)", strerror(errno));
    int frame = fw_video_check();
    return frame > 0 ? FW_FRAME : frame;
}
