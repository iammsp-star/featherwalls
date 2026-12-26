# FeatherWall

A tiny live wallpaper app for low-end devices, written in [Blood](https://github.com/anomalyco/blood).

**Compiler: Blood 0.0.23, exactly.** Blood is pre-alpha and changes often, so other versions may not
work. `package.blood` pins it too.

## What works

| System | State |
|---|---|
| Linux, X11 | Works on a virtual screen with software drawing. Not yet tried on a real graphics card |
| Linux, Wayland | Not written yet, gives a clear error |
| Windows, macOS | Not written yet. Never built or run there |

## Build and run

You need Blood 0.0.23, Clang 16 or newer, and on Debian or Ubuntu `libx11-dev` and `libgl-dev`.

```sh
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
| `frame_clock.blood` | Caps the frame rate and handles pausing |
| `desktop/` | **All** system-specific code: a Blood service and one C file per system |

## Test

```sh
blood check && blood test && blood lint
scripts/test-x11.sh
```

The script runs the built app on private virtual screens.

## Known limits

- With window effects (a compositor), it pauses only when the active window is fullscreen and
  fills the whole screen. Behind maximized windows, or if only one of several monitors is
  covered, it keeps drawing.
- It also pauses behind a see-through fullscreen window, so the wallpaper stands still there.
- Several monitors share one stretched wallpaper.

## License

FeatherWall is free and open source under the [MIT license](LICENSE).
