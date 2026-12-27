# FeatherWall

A tiny live wallpaper app for low-end devices, written in [Blood](https://github.com/anomalyco/blood).

**Compiler: Blood 0.0.23, exactly.** Blood is pre-alpha and changes often, so other versions may not
work. `workspace.blood` pins it too.

## What works

| System | State |
|---|---|
| Linux, X11 | Works on a virtual screen with software drawing. Not yet tried on a real graphics card |
| Linux, Wayland | Not written yet, gives a clear error |
| Windows 11 | Works on one PC with Intel UHD Graphics and one screen. Several monitors have only been tried in Wine |
| Windows 10 | Should work, never tried |
| macOS | Not written yet. Never built or run there |

## Build and run

You need Blood 0.0.23, Clang 16 or newer, and on Debian or Ubuntu `libx11-dev` and `libgl-dev`.

```sh
blood pkg fetch   # once, downloads Blood's test library
BLOOD_CPU=generic blood build featherwall.main -o build/featherwall
build/featherwall
```

`BLOOD_CPU=generic` matters: without it the app won't start on processors older than about 2013.

```sh
build/featherwall --fps 20 my-wallpaper.frag
```

On Windows, build with `BLOOD_CPU=x86-64` and `-o build/featherwall.exe`. To pack a release with its
checksums, run `scripts/release-windows.ps1`. [release/README.txt](release/README.txt) goes into it
and has the requirements, measurements and known limits of the Windows version.

## On Windows

`featherwall.exe` runs behind the desktop icons, on every monitor. Its icon near the clock, maybe
behind the `^` arrow, has a menu:

- **Next wallpaper**: your own shader or video if you named one, then dusk, aurora, waves and stars.
- **Pause**: the picture stands still until you choose it again.
- **Start at login**: with the same wallpaper and `--fps` as now. This writes one value called
  `FeatherWall` to `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run`, and choosing it
  again removes it. If you move `featherwall.exe`, switch it off and on once.
- **Quit FeatherWall**: your normal wallpaper is visible again.

A monitor is not drawn while windows cover it completely. Nothing is drawn while all of them are
covered, the screen is locked or off, or the computer sleeps. The taskbar does not count, and neither
do see-through windows. FeatherWall looks at this when a window comes to the front, is moved or
minimized, and twice a second.

If you start it from a terminal, closing that terminal ends it too.

## Preview

```sh
build/featherwall --preview --stats waves
```

This opens a normal window that starts maximized. Esc or the close button ends it. FeatherWall comes
with `dusk`, `aurora`, `waves` and `stars`; without a name the preview shows `aurora`. These names and `--stats` also
work without `--preview`.

The preview draws each frame once at 50% of the window's width and height, which is a quarter of the
pixels, and stretches it to fill the window. Between frames the app sleeps.

`--stats` prints a line every second:

```
30.0 FPS, 4.1 ms per frame, 50% resolution
```

The frame time is the average time to draw one frame, without the sleep. To measure it, `--stats`
waits for the graphics card after every frame, so leave it off in daily use.

## Videos

```sh
build/featherwall my-video.mp4
```

MP4 and WebM files play in an endless loop, without sound, and fill the screen. What is too wide or
too high is cut off. The player is libmpv 2, which FeatherWall does not include:

- **Windows:** download the newest `mpv-dev-x86_64-….7z` (not `v3`, which needs a newer processor)
  from [mpv-player-windows](https://sourceforge.net/projects/mpv-player-windows/files/libmpv/) and
  put its `libmpv-2.dll` in the folder of `featherwall.exe`. It is about 120 MB. FeatherWall looks
  for it nowhere else.
- **Debian and Ubuntu:** `sudo apt install libmpv2`

libmpv is loaded when the first video is shown and stays loaded until FeatherWall ends. Shaders never
load it.

- **Decoding:** by the graphics card if it can, otherwise by the processor. The line that FeatherWall
  prints when it starts says which. The decoded pictures are copied through normal memory,
  which works with more drivers but costs some processor time.
- **Speed:** a video keeps its own speed. `--fps` only limits how many of its frames are drawn, so
  60 frames per second need `--fps 60`. All of them are decoded.
- **Covered or paused:** decoding stops. The picture and libmpv stay in memory.
- **Safety:** only real MP4 and WebM files are opened. They can't open other files or the network.

Most builds of libmpv are under the GPL. FeatherWall's own code stays under the MIT license, but if
you pass on FeatherWall together with such a libmpv, the GPL applies to the whole package.

## Make a wallpaper

A wallpaper is a GLSL 1.20 fragment shader: a small program that computes the color of each pixel.
FeatherWall gives it `u_time` (seconds) and `u_resolution` (pixels). Don't write a `#version` line.

```glsl
void main() {
    vec2 uv = gl_FragCoord.xy / u_resolution;
    gl_FragColor = vec4(uv, 0.5 + 0.5 * sin(u_time), 1.0);
}
```

## Files

| File | Job |
|---|---|
| `main.blood` | Starts the app and runs the draw loop |
| `options.blood` | Command-line options |
| `wallpaper.blood` | Reads and checks shader files, and checks videos |
| `gallery.blood` | FeatherWall's own wallpapers |
| `stats.blood` | Counts frames for `--stats` |
| `core/` | All decisions, as pure functions: no files, clock or graphics |
| `desktop/` | **All** system-specific code: a Blood service, `x11.c` for Linux, three `windows` files, and for all of them `picture.c`, which draws with OpenGL, and `video.c`, which plays videos with libmpv |

## The core package

| File in `core/` | Job | Used by the app |
|---|---|---|
| `pacing.blood` | When to draw and how long to sleep | Yes |
| `power.blood` | Pause when covered or when the user wants it, 10 FPS on battery, 24 FPS otherwise | Not the battery rule |
| `quality.blood` | Lowers the resolution to as little as 25% when frames are slow, raises it slowly | Not yet |
| `settings.blood` | Understands the settings file. Its first lines show an example | Not yet |
| `playlist.blood` | Which wallpaper is showing | For "next", not yet for changing by itself |

No function there has a `needs` list, which is how Blood marks access to the system. Keep it so.
The tests need no X11: `blood test core`.

## Test

```sh
blood check && blood test && blood lint
scripts/test-x11.sh
scripts/test-video.sh   # needs libmpv-dev and ffmpeg
```

The scripts run the built app on private virtual screens.

## Known limits

- Videos: many MP4 files hold their last picture up to about 50 ms too long where the loop starts
  over, because the decoder has to refill. The WebM test video showed no such dip on a Windows PC.
- Videos need more memory than shaders: at 1920x1080 up to 250 MB on a Windows PC, against 61 MB.
- Linux: decoding videos with the graphics card has not been tried.
- Linux: it pauses only when X11 reports the wallpaper as fully covered. Desktops with window effects
  (a compositor) usually never report that, so there it keeps drawing.
- Linux: several monitors share one stretched wallpaper. The menu and starting at login are missing.
- Windows: after the graphics driver restarts or is updated, the wallpaper comes back by itself if the
  driver reports restarts (`GL_ARB_robustness`). Otherwise restart FeatherWall. So far this has only
  been tried in Wine with a made-up restart.

## License

FeatherWall is free and open source under the [MIT license](LICENSE).
