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

On Windows, build with `BLOOD_CPU=x86-64` and `-o build/featherwall.exe`.

## On Windows

`featherwall.exe` runs behind the desktop icons, on every monitor. Its icon near the clock, maybe
behind the `^` arrow, has a menu:

- **Next wallpaper**: your own file if you named one, then dusk, aurora, waves and stars.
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
| `wallpaper.blood` | Reads and checks wallpaper files |
| `gallery.blood` | FeatherWall's own wallpapers |
| `stats.blood` | Counts frames for `--stats` |
| `core/` | All decisions, as pure functions: no files, clock or graphics |
| `desktop/` | **All** system-specific code: a Blood service, `x11.c` for Linux, three `windows` files, and `picture.c`, which draws with OpenGL on all of them |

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
```

The script runs the built app on private virtual screens.

## Known limits

- Linux: it pauses only when X11 reports the wallpaper as fully covered. Desktops with window effects
  (a compositor) usually never report that, so there it keeps drawing.
- Linux: several monitors share one stretched wallpaper. The menu and starting at login are missing.
- Windows: if the graphics driver restarts or is updated, the wallpaper may stay black until you
  restart FeatherWall.

## License

FeatherWall is free and open source under the [MIT license](LICENSE).
