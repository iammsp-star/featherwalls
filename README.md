# FeatherWall

A tiny live wallpaper app for low-end devices, written in [Blood](https://github.com/anomalyco/blood).

**Compiler: Blood 0.0.23, exactly.** Blood is pre-alpha and changes often, so other versions may not
work. `workspace.blood` pins it too.

## What works

| System | State |
|---|---|
| Linux, X11 | Works on a virtual screen with software drawing. Not yet tried on a real graphics card |
| Linux, Wayland | Not written yet, gives a clear error |
| Windows, macOS | Not written yet. Never built or run there |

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
| `core/` | All decisions, as pure functions: no files, clock or graphics |
| `desktop/` | **All** system-specific code: a Blood service and one C file per system |

## The core package

| File in `core/` | Job | Used by the app |
|---|---|---|
| `pacing.blood` | When to draw and how long to sleep | Yes |
| `power.blood` | Pause when covered, 10 FPS on battery, 24 FPS otherwise | Only the pause |
| `quality.blood` | Lowers the resolution to as little as 25% when frames are slow, raises it slowly | Not yet |
| `settings.blood` | Understands the settings file. Its first lines show an example | Not yet |
| `playlist.blood` | Which wallpaper is showing | Not yet |

No function there has a `needs` list, which is how Blood marks access to the system. Keep it so.
The tests need no X11: `blood test core`.

## Test

```sh
blood check && blood test && blood lint
scripts/test-x11.sh
```

The script runs the built app on private virtual screens.

## Known limits

- It pauses only when X11 reports the wallpaper as fully covered. Desktops with window effects
  (a compositor) usually never report that, so there it keeps drawing.
- Several monitors share one stretched wallpaper.

## License

FeatherWall is free and open source under the [MIT license](LICENSE).
