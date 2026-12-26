/* Draws the wallpaper with OpenGL 2.1. The same on every system.
 *
 * Below 100 percent the shader draws into a small texture, which is then stretched over the
 * window. Half the width and half the height is a quarter of the pixels, so a quarter of the work. */
#define _CRT_SECURE_NO_WARNINGS /* Windows: sscanf is fine for a version number */
#include "picture.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <GL/gl.h>
#ifndef APIENTRY
#define APIENTRY
#endif

/* Windows only ships the names of OpenGL 1.1. These values are the same everywhere. */
#ifndef GL_VERSION_2_1
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_ARRAY_BUFFER 0x8892
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER 0x8D40
#endif

/* ---- Functions we load. X(result, name, arguments) makes a pointer called p_name. ---- */

#define GL_FUNCTIONS(X)                                                                    \
    X(const GLubyte *, glGetString, (GLenum))                                              \
    X(GLenum, glGetError, (void))                                                          \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei))                                  \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei))                                        \
    X(void, glDisable, (GLenum))                                                           \
    X(void, glFinish, (void))                                                              \
    X(void, glGenTextures, (GLsizei, GLuint *))                                            \
    X(void, glBindTexture, (GLenum, GLuint))                                               \
    X(void, glTexParameteri, (GLenum, GLenum, GLint))                                      \
    X(void, glTexImage2D,                                                                  \
      (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))       \
    X(void, glDeleteTextures, (GLsizei, const GLuint *))
#define GL2_FUNCTIONS(X)                                                                   \
    X(GLuint, glCreateShader, (GLenum))                                                    \
    X(void, glShaderSource, (GLuint, GLsizei, const char *const *, const GLint *))         \
    X(void, glCompileShader, (GLuint))                                                     \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint *))                                      \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, char *))                      \
    X(void, glDeleteShader, (GLuint))                                                      \
    X(GLuint, glCreateProgram, (void))                                                     \
    X(void, glAttachShader, (GLuint, GLuint))                                              \
    X(void, glBindAttribLocation, (GLuint, GLuint, const char *))                          \
    X(void, glLinkProgram, (GLuint))                                                       \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint *))                                     \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei *, char *))                     \
    X(void, glDeleteProgram, (GLuint))                                                     \
    X(void, glUseProgram, (GLuint))                                                        \
    X(GLint, glGetUniformLocation, (GLuint, const char *))                                 \
    X(void, glUniform1f, (GLint, GLfloat))                                                 \
    X(void, glUniform2f, (GLint, GLfloat, GLfloat))                                        \
    X(void, glGenBuffers, (GLsizei, GLuint *))                                             \
    X(void, glBindBuffer, (GLenum, GLuint))                                                \
    X(void, glBufferData, (GLenum, ptrdiff_t, const void *, GLenum))                       \
    X(void, glDeleteBuffers, (GLsizei, const GLuint *))                                    \
    X(void, glVertexAttribPointer,                                                         \
      (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))                           \
    X(void, glEnableVertexAttribArray, (GLuint))                                           \
    X(void, glDisableVertexAttribArray, (GLuint))
/* Drawing into a texture. Newer than OpenGL 2.1, but nearly every 2.1 driver has it as an
 * extension, sometimes only under names that end in EXT. */
#define TARGET_FUNCTIONS(X)                                                                \
    X(void, glGenFramebuffers, (GLsizei, GLuint *))                                        \
    X(void, glBindFramebuffer, (GLenum, GLuint))                                           \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))               \
    X(GLenum, glCheckFramebufferStatus, (GLenum))                                          \
    X(void, glDeleteFramebuffers, (GLsizei, const GLuint *))
#define DECLARE(result, name, arguments) static result(APIENTRY *p_##name) arguments;
GL_FUNCTIONS(DECLARE)
GL2_FUNCTIONS(DECLARE)
TARGET_FUNCTIONS(DECLARE)

/* ---- State ---- */

static struct {
    int started;
    int plays_video; /* instead of the shader */
    int width, height; /* of the window */
    GLuint wallpaper, stretch, buffer;
    GLint u_time, u_resolution, u_window, u_part, u_texture;
    GLuint target, texture; /* the small picture */
    int target_width, target_height;
    int checked_first_frame;
} pic;

static char error_text[4096];

int fw_fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(error_text, sizeof error_text, format, args);
    va_end(args);
    return -1;
}

size_t fw_copy(const char *text, uint8_t *out, size_t cap) {
    size_t n = strlen(text);
    if (n > cap) n = cap;
    memcpy(out, text, n);
    return n;
}

size_t fw_error(uint8_t *out, size_t cap) { return fw_copy(error_text, out, cap); }

/* ---- Start and stop ---- */

static const char *gl_text(GLenum what) {
    const char *text = (const char *)p_glGetString(what);
    return text ? text : "?";
}

/* A suffix for the names of TARGET_FUNCTIONS, or NULL if the driver has none of them. */
static const char *target_suffix(int major) {
    const char *extensions = gl_text(GL_EXTENSIONS);
    if (major >= 3 || strstr(extensions, "GL_ARB_framebuffer_object")) return "";
    return strstr(extensions, "GL_EXT_framebuffer_object") ? "EXT" : NULL;
}

/* Points OpenGL at our triangle, or at nothing: libmpv expects to find and leaves OpenGL's
 * settings the way they are in a new program. */
static void use_triangle(int on) {
    p_glBindBuffer(GL_ARRAY_BUFFER, on ? pic.buffer : 0);
    if (on) {
        p_glEnableVertexAttribArray(0);
        p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    } else {
        p_glDisableVertexAttribArray(0);
        p_glUseProgram(0);
        p_glBindTexture(GL_TEXTURE_2D, 0);
    }
}

int fw_picture_start(void) {
#define FIND(result, name, arguments)                                                      \
    if (!(p_##name = (result(APIENTRY *) arguments)fw_find_gl(#name)))                     \
        return fw_fail("the graphics driver has no %s", #name);
    GL_FUNCTIONS(FIND)
    int major = 0, minor = 0;
    const char *version = gl_text(GL_VERSION);
    if (sscanf(version, "%d.%d", &major, &minor) != 2)
        return fw_fail("the graphics driver did not report an OpenGL version");
    if (major < 2 || (major == 2 && minor < 1))
        return fw_fail("OpenGL 2.1 is needed, but the graphics driver only offers \"%s\"", version);
    GL2_FUNCTIONS(FIND)

    const char *suffix = target_suffix(major);
    if (suffix) {
        char full[64];
#define FIND_TARGET(result, name, arguments)                                               \
    snprintf(full, sizeof full, "%s%s", #name, suffix);                                    \
    if (!(p_##name = (result(APIENTRY *) arguments)fw_find_gl(full)))                      \
        return fw_fail("the graphics driver has no %s", full);
        TARGET_FUNCTIONS(FIND_TARGET)
    }

    /* One triangle big enough to cover the whole window. */
    static const GLfloat corners[] = {-1, -1, 3, -1, -1, 3};
    p_glGenBuffers(1, &pic.buffer);
    p_glBindBuffer(GL_ARRAY_BUFFER, pic.buffer);
    p_glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
    use_triangle(1);
    p_glDisable(GL_DEPTH_TEST);
    p_glDisable(GL_DITHER);
    pic.started = 1;
    return 0;
}

void fw_picture_resize(int width, int height) {
    pic.width = width;
    pic.height = height;
}

void fw_picture_stop(void) {
    fw_video_stop();
    if (pic.started) {
        if (pic.wallpaper) p_glDeleteProgram(pic.wallpaper);
        if (pic.stretch) p_glDeleteProgram(pic.stretch);
        if (pic.target) p_glDeleteFramebuffers(1, &pic.target);
        if (pic.texture) p_glDeleteTextures(1, &pic.texture);
        p_glDeleteBuffers(1, &pic.buffer);
    }
    memset(&pic, 0, sizeof pic);
    p_glGenFramebuffers = NULL;
}

void fw_picture_describe(char *out, size_t cap) {
    snprintf(out, cap, "OpenGL %.3s on %s", gl_text(GL_VERSION), gl_text(GL_RENDERER));
    size_t used = strlen(out);
    if (*fw_video_describe()) snprintf(out + used, cap - used, ", %s", fw_video_describe());
}

/* ---- Shaders ---- */

static GLuint compile(GLenum kind, int parts, const char *const *text, const GLint *lengths) {
    GLuint shader = p_glCreateShader(kind);
    if (!shader) return (void)fw_fail("the graphics driver could not create a shader"), 0u;
    p_glShaderSource(shader, parts, text, lengths);
    p_glCompileShader(shader);
    GLint ok = 0;
    p_glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    char log[2048] = "";
    p_glGetShaderInfoLog(shader, sizeof log, NULL, log);
    fw_fail("the wallpaper's shader has an error:\n%s", log);
    p_glDeleteShader(shader);
    return 0;
}

/* Builds a program that covers the window. Returns 0 after a failure. */
static GLuint build(int parts, const char *const *fragment_text, const GLint *lengths) {
    const char *vertex_text[] = {"#version 120\nattribute vec2 a_pos;\n"
                                 "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }\n"};
    GLuint vertex = compile(GL_VERTEX_SHADER, 1, vertex_text, NULL);
    if (!vertex) return 0;
    GLuint fragment = compile(GL_FRAGMENT_SHADER, parts, fragment_text, lengths);
    if (!fragment) {
        p_glDeleteShader(vertex);
        return 0;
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
    if (ok) return program;
    char log[2048] = "";
    p_glGetProgramInfoLog(program, sizeof log, NULL, log);
    p_glDeleteProgram(program);
    fw_fail("the wallpaper's shader has an error:\n%s", log);
    return 0;
}

int32_t fw_set_shader(const uint8_t *source, size_t len) {
    if (!pic.started) return fw_fail("the wallpaper is not open");
    if (len > 1u << 24) return fw_fail("the wallpaper's shader is too long");
    /* "#line 0" makes the user's first line number 1 in error messages. */
    const char *text[] = {
        "#version 120\nuniform float u_time;\nuniform vec2 u_resolution;\n#line 0\n",
        (const char *)source, "\n"};
    const GLint lengths[] = {-1, (GLint)len, -1};
    GLuint program = build(3, text, lengths);
    if (!program) return -1;
    if (pic.wallpaper) p_glDeleteProgram(pic.wallpaper);
    pic.wallpaper = program;
    pic.u_time = p_glGetUniformLocation(program, "u_time");
    pic.u_resolution = p_glGetUniformLocation(program, "u_resolution");
    pic.checked_first_frame = 0;
    if (pic.plays_video) {
        fw_video_stop();
        use_triangle(1);
        pic.plays_video = 0;
    }
    return 0;
}

int32_t fw_set_video(const uint8_t *path, size_t len) {
    char text[4096];
    if (!pic.started) return fw_fail("the wallpaper is not open");
    if (len >= sizeof text) return fw_fail("the path of the video is too long");
    memcpy(text, path, len);
    text[len] = 0;
    use_triangle(0);
    pic.plays_video = 1;
    return fw_video_start(text, fw_is_still());
}

/* ---- Drawing ---- */

/* Makes the texture for the small picture, or a bigger one if it no longer fits. It never shrinks,
 * so monitors of different sizes can share it. */
static int prepare_target(int width, int height) {
    if (pic.target_width >= width && pic.target_height >= height) return 0;
    if (width < pic.target_width) width = pic.target_width;
    if (height < pic.target_height) height = pic.target_height;
    if (!p_glGenFramebuffers)
        return fw_fail("this graphics driver cannot draw at a lower resolution");
    if (!pic.target) {
        const char *text[] = {"#version 120\nuniform sampler2D u_picture;\nuniform vec2 u_window;\n"
                              "uniform vec2 u_part;\nuniform vec2 u_texture;\n"
                              "void main() {\n"
                              "    vec2 at = gl_FragCoord.xy / u_window * u_part;\n"
                              /* Stops the blending at the edge of the part that we use. */
                              "    at = clamp(at, vec2(0.5), u_part - 0.5);\n"
                              "    gl_FragColor = texture2D(u_picture, at / u_texture);\n"
                              "}\n"};
        pic.stretch = build(1, text, NULL);
        if (!pic.stretch) return -1;
        pic.u_window = p_glGetUniformLocation(pic.stretch, "u_window");
        pic.u_part = p_glGetUniformLocation(pic.stretch, "u_part");
        pic.u_texture = p_glGetUniformLocation(pic.stretch, "u_texture");
        p_glGenFramebuffers(1, &pic.target);
        p_glGenTextures(1, &pic.texture);
        p_glBindTexture(GL_TEXTURE_2D, pic.texture);
        /* LINEAR blends neighbours, so the stretched picture is soft instead of blocky. */
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    p_glBindFramebuffer(GL_FRAMEBUFFER, pic.target);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pic.texture, 0);
    GLenum status = p_glCheckFramebufferStatus(GL_FRAMEBUFFER);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        return fw_fail("the graphics driver refused a %dx%d picture (0x%04X)", width, height, status);
    pic.target_width = width;
    pic.target_height = height;
    return 0;
}

static void draw_wallpaper(float seconds, int width, int height) {
    p_glViewport(0, 0, width, height);
    p_glUseProgram(pic.wallpaper);
    p_glUniform1f(pic.u_time, seconds);
    p_glUniform2f(pic.u_resolution, (GLfloat)width, (GLfloat)height);
    p_glDrawArrays(GL_TRIANGLES, 0, 3);
}

/* A part of a length, rounded, and never zero. */
static int part(int length, int percent) {
    int n = (length * percent + 50) / 100;
    return n > 0 ? n : 1;
}

int fw_picture_draw(float seconds, int32_t percent) {
    if (pic.plays_video) return fw_video_draw(pic.width, pic.height);
    if (!pic.wallpaper) return fw_fail("no wallpaper is loaded");
    if (percent < 1 || percent > 100) return fw_fail("%d%% is not a usable resolution", (int)percent);
    if (percent == 100) {
        draw_wallpaper(seconds, pic.width, pic.height);
    } else {
        int width = part(pic.width, percent), height = part(pic.height, percent);
        if (prepare_target(width, height)) return -1;
        p_glBindFramebuffer(GL_FRAMEBUFFER, pic.target);
        draw_wallpaper(seconds, width, height);
        p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
        p_glViewport(0, 0, pic.width, pic.height);
        p_glUseProgram(pic.stretch);
        p_glUniform2f(pic.u_window, (GLfloat)pic.width, (GLfloat)pic.height);
        p_glUniform2f(pic.u_part, (GLfloat)width, (GLfloat)height);
        p_glUniform2f(pic.u_texture, (GLfloat)pic.target_width, (GLfloat)pic.target_height);
        p_glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (!pic.checked_first_frame) { /* asking makes the CPU wait, so only ask once */
        pic.checked_first_frame = 1;
        GLenum error = p_glGetError();
        if (error) return fw_fail("drawing failed (OpenGL error 0x%04X)", error);
    }
    return 0;
}

void fw_finish(void) {
    if (pic.started) p_glFinish();
}
