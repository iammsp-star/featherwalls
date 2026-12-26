# Can Blood do what FeatherWall needs?

Small throwaway programs for Blood 0.0.23. They are not part of the app. Each window is blue
(`#336699`) for a few seconds and then closes. OpenGL paints orange (`#CC6633`) over the blue, so orange
proves that its picture reached the screen.

| Folder | What it tries | C code |
|---|---|---|
| `hello` | A new project, unchanged | none |
| `os-call-windows`, `os-call-linux` | One real system call | none |
| `window-windows` | A window behind the icons on Windows 10 and 11, including the 24H2 layout. `gl` paints it with OpenGL 2.1 | none |
| `window-linux-x11` | A desktop-type window, painted with OpenGL 2.1 | none |
| `window-linux-wayland` | A background surface through wlr-layer-shell | `wall.c`, plus generated protocol files |
| `window-macos` | A window at the desktop level. Compiled only, never run on a Mac | none |

In each folder: `blood build <package>.main -o <program>`, then run the program.
