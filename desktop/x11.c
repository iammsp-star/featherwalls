/* Linux X11: a click-through "desktop" window, drawn with OpenGL 2.1.
 *
 * Every library is loaded while running, not linked, so a computer without a graphics
 * driver gets an error message instead of a program that refuses to start. */
#define _GNU_SOURCE
#include "desktop.h"
#include <GL/glx.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- Functions we load. X(name) makes a pointer called p_name of the right type. ---- */

#define X11_FUNCTIONS(X)                                                                   \
    X(XOpenDisplay) X(XCloseDisplay) X(XSetErrorHandler) X(XSync) X(XInternAtom)           \
    X(XCreateColormap) X(XFreeColormap) X(XCreateWindow) X(XDestroyWindow) X(XMapWindow)   \
    X(XLowerWindow) X(XMoveResizeWindow) X(XStoreName) X(XChangeProperty) X(XSelectInput)  \
    X(XPending) X(XNextEvent) X(XFree) X(XGetWindowProperty) X(XGetWindowAttributes)       \
    X(XTranslateCoordinates)
#define GLX_FUNCTIONS(X)                                                                   \
    X(glXQueryExtension) X(glXChooseVisual) X(glXCreateContext) X(glXDestroyContext)       \
    X(glXMakeCurrent) X(glXSwapBuffers) X(glXQueryExtensionsString)                        \
    X(glXGetProcAddressARB) X(glGetString) X(glGetError) X(glViewport) X(glDrawArrays)     \
    X(glDisable)
#define DECLARE(name) static __typeof__(name) *p_##name;
X11_FUNCTIONS(DECLARE)
GLX_FUNCTIONS(DECLARE)

/* OpenGL 2.x functions are found through glXGetProcAddressARB. */
#define GL2_FUNCTIONS(X)                                                                   \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource)      \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLGETSHADERIVPROC, glGetShaderiv)      \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                                       \
    X(PFNGLDELETESHADERPROC, glDeleteShader) X(PFNGLCREATEPROGRAMPROC, glCreateProgram)    \
    X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram)        \
    X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation)                                   \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                               \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                                     \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) X(PFNGLUSEPROGRAMPROC, glUseProgram)        \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                                   \
    X(PFNGLUNIFORM1FPROC, glUniform1f) X(PFNGLUNIFORM2FPROC, glUniform2f)                  \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer)              \
    X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)        \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)                                 \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray)
#define DECLARE2(type, name) static type p_##name;
GL2_FUNCTIONS(DECLARE2)

/* ---- State ---- */

static struct {
    Display *display;
    Window root, window;
    Colormap colormap;
    GLXContext context;
    int width, height;
    GLuint program, buffer;
    GLint u_time, u_resolution;
    int checked_first_frame;
    Atom active_window, wm_state, fullscreen;
    Window active;            /* the window in use, or None */
    int look_again;           /* the active window may have changed */
    int obscured;             /* X11 says other windows hide us */
    int fullscreen_above;     /* the active window is fullscreen and hides us */
    int covered;              /* what fw_wait last reported */
} fw;

static char error_text[4096];
static int last_x_error;

static int fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(error_text, sizeof error_text, format, args);
    va_end(args);
    return -1;
}

static size_t copy(const char *text, uint8_t *out, size_t cap) {
    size_t n = strlen(text);
    if (n > cap) n = cap;
    memcpy(out, text, n);
    return n;
}

size_t fw_error(uint8_t *out, size_t cap) { return copy(error_text, out, cap); }

/* ---- Loading ---- */

static int load_libraries(void) {
    void *x11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!x11) return fail("the X11 library is missing (%s)", dlerror());
    void *gl = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!gl) return fail("no OpenGL driver is installed (%s)", dlerror());
    /* Never unloaded: drivers often leave exit handlers inside these libraries. */
#define FROM(lib, name)                                                                    \
    if (!(p_##name = (__typeof__(p_##name))dlsym(lib, #name)))                             \
        return fail("a system library is too old: it has no %s", #name);
#define FROM_X11(name) FROM(x11, name)
#define FROM_GL(name) FROM(gl, name)
    X11_FUNCTIONS(FROM_X11)
    GLX_FUNCTIONS(FROM_GL)
    return 0;
}

static int load_gl2(void) {
    const char *version = (const char *)p_glGetString(GL_VERSION);
    int major = 0, minor = 0;
    if (!version || sscanf(version, "%d.%d", &major, &minor) != 2)
        return fail("the graphics driver did not report an OpenGL version");
    if (major < 2 || (major == 2 && minor < 1))
        return fail("OpenGL 2.1 is needed, but the graphics driver only offers \"%s\"", version);
#define FROM_DRIVER(type, name)                                                            \
    if (!(p_##name = (type)p_glXGetProcAddressARB((const GLubyte *)#name)))                \
        return fail("the graphics driver has no %s", #name);
    GL2_FUNCTIONS(FROM_DRIVER)
    return 0;
}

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
    return code ? fail("the X11 server refused %s (error %d)", doing, code) : 0;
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
    fw.width = DisplayWidth(fw.display, screen);
    fw.height = DisplayHeight(fw.display, screen);
    if (!p_glXQueryExtension(fw.display, &a, &b))
        return fail("this X11 server cannot show OpenGL (it has no GLX)");

    /* A flat picture needs no depth, stencil or alpha, which saves memory. */
    int wanted[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 5, GLX_GREEN_SIZE, 5,
                    GLX_BLUE_SIZE, 5, None};
    XVisualInfo *visual = p_glXChooseVisual(fw.display, screen, wanted);
    if (!visual) return fail("the graphics driver offers no usable picture format");
    XSetWindowAttributes attributes = {0};
    attributes.colormap = fw.colormap =
        p_XCreateColormap(fw.display, fw.root, visual->visual, AllocNone);
    attributes.event_mask = StructureNotifyMask | VisibilityChangeMask;
    fw.window = p_XCreateWindow(fw.display, fw.root, 0, 0, (unsigned)fw.width,
                                (unsigned)fw.height, 0, visual->depth, InputOutput,
                                visual->visual,
                                CWColormap | CWBorderPixel | CWBackPixel | CWEventMask,
                                &attributes);
    fw.context = p_glXCreateContext(fw.display, visual, NULL, True);
    p_XFree(visual);
    if (check_x("to create the wallpaper window")) return -1;
    if (!fw.context) return fail("the graphics driver could not start OpenGL");
    set_desktop_hints();
    make_click_through();
    if (!p_glXMakeCurrent(fw.display, fw.window, fw.context))
        return fail("the graphics driver could not draw to the window");
    if (check_x("to start OpenGL") || load_gl2()) return -1;
    wait_for_screen_refresh();

    /* The root window tells us when the screen changes size or another window becomes active. */
    p_XSelectInput(fw.display, fw.root, StructureNotifyMask | PropertyChangeMask);
    fw.active_window = atom("_NET_ACTIVE_WINDOW");
    fw.wm_state = atom("_NET_WM_STATE");
    fw.fullscreen = atom("_NET_WM_STATE_FULLSCREEN");
    fw.look_again = 1; /* a window may already be fullscreen */
    p_XMapWindow(fw.display, fw.window);
    p_XLowerWindow(fw.display, fw.window);
    return check_x("to show the wallpaper window");
}

static int is_set(const char *name) {
    const char *value = getenv(name);
    return value && *value;
}

int32_t fw_open(void) {
    if (fw.display) return fail("the wallpaper is already open");
    if (is_set("WAYLAND_DISPLAY"))
        return fail("Wayland is not supported yet. For now, log in to an X11 session");
    if (!is_set("DISPLAY")) return fail("no graphical desktop was found (DISPLAY is not set)");
    if (load_libraries()) return -1;
    fw.display = p_XOpenDisplay(NULL);
    if (!fw.display) return fail("cannot connect to the X11 display \"%s\"", getenv("DISPLAY"));
    last_x_error = 0;
    p_XSetErrorHandler(on_x_error);
    if (open_window()) {
        fw_close(); /* keeps error_text */
        return -1;
    }
    return 0;
}

void fw_close(void) {
    if (!fw.display) return;
    if (fw.context) {
        if (fw.program) p_glDeleteProgram(fw.program);
        if (fw.buffer) p_glDeleteBuffers(1, &fw.buffer);
        p_glXMakeCurrent(fw.display, None, NULL);
        p_glXDestroyContext(fw.display, fw.context);
    }
    if (fw.window) p_XDestroyWindow(fw.display, fw.window);
    if (fw.colormap) p_XFreeColormap(fw.display, fw.colormap);
    p_XCloseDisplay(fw.display);
    memset(&fw, 0, sizeof fw);
}

size_t fw_describe(uint8_t *out, size_t cap) {
    if (!fw.context) return copy("not open", out, cap);
    char text[512];
    const char *device = (const char *)p_glGetString(GL_RENDERER);
    const char *version = (const char *)p_glGetString(GL_VERSION);
    snprintf(text, sizeof text, "Linux X11, %dx%d, OpenGL %.3s on %s", fw.width, fw.height,
             version ? version : "?", device ? device : "an unnamed device");
    return copy(text, out, cap);
}

/* ---- Drawing ---- */

static GLuint compile(GLenum kind, int parts, const char **text, const GLint *lengths) {
    GLuint shader = p_glCreateShader(kind);
    if (!shader) return (void)fail("the graphics driver could not create a shader"), 0u;
    p_glShaderSource(shader, parts, text, lengths);
    p_glCompileShader(shader);
    GLint ok = 0;
    p_glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    char log[2048] = "";
    p_glGetShaderInfoLog(shader, sizeof log, NULL, log);
    fail("the wallpaper's shader has an error:\n%s", log);
    p_glDeleteShader(shader);
    return 0;
}

int32_t fw_set_shader(const uint8_t *source, size_t len) {
    if (!fw.context) return fail("the wallpaper is not open");
    if (len > 1u << 24) return fail("the wallpaper's shader is too long");
    const char *vertex_text[] = {"#version 120\nattribute vec2 a_pos;\n"
                                 "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }\n"};
    /* "#line 0" makes the user's first line number 1 in error messages. */
    const char *fragment_text[] = {
        "#version 120\nuniform float u_time;\nuniform vec2 u_resolution;\n#line 0\n",
        (const char *)source, "\n"};
    const GLint lengths[] = {-1, (GLint)len, -1};

    GLuint vertex = compile(GL_VERTEX_SHADER, 1, vertex_text, NULL);
    if (!vertex) return -1;
    GLuint fragment = compile(GL_FRAGMENT_SHADER, 3, fragment_text, lengths);
    if (!fragment) {
        p_glDeleteShader(vertex);
        return -1;
    }
    GLuint program = p_glCreateProgram();
    p_glAttachShader(program, vertex);
    p_glAttachShader(program, fragment);
    p_glBindAttribLocation(program, 0, "a_pos");
    p_glLinkProgram(program);
    p_glDeleteShader(vertex);
    p_glDeleteShader(fragment);
    GLint ok = 0;
    p_glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = "";
        p_glGetProgramInfoLog(program, sizeof log, NULL, log);
        p_glDeleteProgram(program);
        return fail("the wallpaper's shader has an error:\n%s", log);
    }

    if (fw.program) p_glDeleteProgram(fw.program);
    fw.program = program;
    fw.u_time = p_glGetUniformLocation(program, "u_time");
    fw.u_resolution = p_glGetUniformLocation(program, "u_resolution");
    fw.checked_first_frame = 0;
    p_glUseProgram(program);
    if (!fw.buffer) {
        /* One triangle big enough to cover the whole screen. */
        static const GLfloat corners[] = {-1, -1, 3, -1, -1, 3};
        p_glGenBuffers(1, &fw.buffer);
        p_glBindBuffer(GL_ARRAY_BUFFER, fw.buffer);
        p_glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
        p_glEnableVertexAttribArray(0);
        p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
        p_glDisable(GL_DEPTH_TEST);
        p_glDisable(GL_DITHER);
    }
    return 0;
}

int32_t fw_draw(float seconds) {
    if (!fw.program) return fail("no wallpaper is loaded");
    p_glViewport(0, 0, fw.width, fw.height);
    p_glUniform1f(fw.u_time, seconds);
    p_glUniform2f(fw.u_resolution, (GLfloat)fw.width, (GLfloat)fw.height);
    p_glDrawArrays(GL_TRIANGLES, 0, 3);
    if (!fw.checked_first_frame) { /* asking makes the CPU wait, so only ask once */
        fw.checked_first_frame = 1;
        GLenum error = p_glGetError();
        if (error) return fail("drawing failed (OpenGL error 0x%04X)", error);
    }
    p_glXSwapBuffers(fw.display, fw.window);
    return 0;
}

/* ---- Fullscreen windows ----
 *
 * With window effects (a compositor), X11 never says that we are hidden. So we also ask the
 * window manager which window is active, and whether that one is fullscreen. Any window can
 * close while we ask about it. Then the calls below fail, and on_x_error ignores the error. */

/* Reads a list of 32-bit values. Free *values with XFree. Returns how many there are. */
static unsigned long read_property(Window window, Atom name, unsigned long **values) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char *data = NULL;
    *values = NULL;
    if (p_XGetWindowProperty(fw.display, window, name, 0, 64, False, AnyPropertyType, &type,
                             &format, &count, &left, &data) != Success)
        return 0;
    *values = (unsigned long *)data;
    return format == 32 ? count : 0;
}

/* Follows the active window, so that we hear when it changes, moves or closes. */
static void follow_active_window(void) {
    unsigned long *values;
    Window active = read_property(fw.root, fw.active_window, &values) ? values[0] : None;
    if (values) p_XFree(values);
    if (active == fw.window || active == fw.root) active = None; /* keep our own events */
    if (active == fw.active) return;
    if (fw.active) p_XSelectInput(fw.display, fw.active, NoEventMask);
    fw.active = active;
    if (active) p_XSelectInput(fw.display, active, StructureNotifyMask | PropertyChangeMask);
}

/* A fullscreen window on one of several monitors does not hide us, so its size counts too. */
static int active_window_hides_us(void) {
    if (!fw.active) return 0;
    unsigned long *states;
    unsigned long count = read_property(fw.active, fw.wm_state, &states);
    int fullscreen = 0;
    for (unsigned long i = 0; i < count; i++) fullscreen |= states[i] == fw.fullscreen;
    if (states) p_XFree(states);
    if (!fullscreen) return 0;

    XWindowAttributes window;
    int x = 0, y = 0;
    Window child;
    if (!p_XGetWindowAttributes(fw.display, fw.active, &window) ||
        window.map_state != IsViewable ||
        !p_XTranslateCoordinates(fw.display, fw.active, fw.root, 0, 0, &x, &y, &child))
        return 0;
    int border = window.border_width; /* outside the size, but it hides us too */
    return x <= border && y <= border && x + window.width + border >= fw.width &&
           y + window.height + border >= fw.height;
}

/* ---- Events ---- */

int32_t fw_wait(int64_t timeout_ns) {
    if (!fw.display) return fail("the wallpaper is not open");
    if (p_XPending(fw.display) == 0 && !fw.look_again) {
        struct pollfd fd = {.fd = ConnectionNumber(fw.display), .events = POLLIN};
        struct timespec limit = {.tv_sec = (time_t)(timeout_ns / 1000000000),
                                 .tv_nsec = (long)(timeout_ns % 1000000000)};
        if (ppoll(&fd, 1, timeout_ns < 0 ? NULL : &limit, NULL) < 0 && errno != EINTR)
            return fail("waiting for the desktop failed (%s)", strerror(errno));
    }
    while (p_XPending(fw.display) > 0) {
        XEvent event;
        p_XNextEvent(fw.display, &event);
        if (event.type == VisibilityNotify) {
            fw.obscured = event.xvisibility.state == VisibilityFullyObscured;
        } else if (event.type == PropertyNotify) {
            if (event.xproperty.atom == fw.active_window || event.xproperty.atom == fw.wm_state)
                fw.look_again = 1;
        } else if (event.type == MapNotify || event.type == UnmapNotify) {
            fw.look_again = 1;
        } else if (event.type == ConfigureNotify) {
            fw.look_again = 1;
            int width = event.xconfigure.width, height = event.xconfigure.height;
            if (width < 1 || height < 1) continue;
            if (event.xconfigure.window == fw.root) {
                p_XMoveResizeWindow(fw.display, fw.window, 0, 0, (unsigned)width,
                                    (unsigned)height);
            } else if (event.xconfigure.window == fw.window) {
                fw.width = width;
                fw.height = height;
            }
        } else if (event.type == DestroyNotify && event.xdestroywindow.window == fw.window) {
            fw.window = None;
            return fail("the wallpaper window was closed by another program");
        } else if (event.type == DestroyNotify && event.xdestroywindow.window == fw.active) {
            fw.active = None;
            fw.look_again = 1;
        }
    }
    if (fw.look_again) {
        fw.look_again = 0;
        follow_active_window();
        fw.fullscreen_above = active_window_hides_us();
    }
    int covered = fw.obscured || fw.fullscreen_above;
    if (covered == fw.covered) return FW_NOTHING;
    fw.covered = covered;
    return covered ? FW_COVERED : FW_VISIBLE;
}
