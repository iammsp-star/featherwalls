FeatherWall 0.1.0 (pre-alpha) for 64-bit Windows
================================================

A small live wallpaper that runs behind your desktop icons.

PRE-ALPHA: this is an early test version. It has run on one PC only, things can break, and options
can change in the next version. It is written in Blood 0.0.23, a programming language that is
pre-alpha itself.


START AND STOP
--------------
1. Unpack the whole ZIP file into a folder of your choice.
2. Open featherwall.exe. The program is not signed, so Windows may warn you first.
3. Its icon near the clock (maybe behind the ^ arrow) has a menu: Next wallpaper, Pause, Start at
   login, Quit FeatherWall.

To choose a wallpaper or a lower speed, start it from a terminal:

    .\featherwall.exe aurora
    .\featherwall.exe --fps 15 my-wallpaper.frag
    .\featherwall.exe --help

Built in are dusk, aurora, waves and stars. Your own GLSL 1.20 fragment shaders work too.
MP4 and WebM videos need libmpv-2.dll beside featherwall.exe. It is not included. See
https://github.com/iammsp-star/featherwalls#videos

To remove FeatherWall, switch off "Start at login" in its menu, quit it and delete the folder.


WHAT IT NEEDS
-------------
Blood version   0.0.23, only to build it. To run it you need neither Blood nor any other download.
Windows         Tested on Windows 11 Home, build 26300. Windows 10 should work but was never tried.
Processor       Any 64-bit Intel or AMD processor (x86-64 with SSE2). This comes from inspecting the
                program's instructions. The only one tested is an Intel Core i3-10110U.
Graphics        OpenGL 2.1 with framebuffer objects, and the driver from the maker of the graphics
                card. This comes from the program's code. The only one tested is Intel UHD Graphics
                with driver 30.0.101.2079.


MEASURED
--------
On 2026-12-27, with this featherwall.exe, on this PC: Core i3-10110U, Intel UHD Graphics, 8 GB RAM,
Windows 11, 1366x768, plugged in. 1 MB is 1,000,000 bytes.

Program file         744,448 bytes
Start to exit        279 ms with one drawn frame (middle value of 10 starts, 262 to 310 ms)
Closing              94 ms (one try)

At 30 frames per second, over 18 seconds for each wallpaper:

                     dusk     aurora   waves    stars
Processor, one core  5.0 %    5.3 %    5.3 %    5.2 %
Graphics (3D)        5.6 %    5.9 %    6.9 %    7.3 %
Memory in RAM        63.4 MB  63.8 MB  63.4 MB  63.4 MB
Private memory       17.7 MB  17.7 MB  17.6 MB  17.8 MB

Memory leak test: aurora ran for 80 minutes. The PC was in use, so windows covered the wallpaper for
part of that time: it was drawing for 45 minutes in total and for about 21 minutes at the longest
without a break. From minute 5 to the end, private memory stayed between 17.1 and 17.8 MB, and open
handles stayed at 240 or 241. There was no sign of a leak.


KNOWN LIMITS
------------
- Tested on one PC with one screen. Several monitors were only tried in an emulator.
- Not tried on a real PC: sleep, locking, changing monitors, and the menu with "Start at login".
- After a graphics driver restart the wallpaper should come back by itself. This was only tried in
  an emulator, and needs a driver that reports restarts. Otherwise restart FeatherWall.
- In the 80-minute run, 20 of 2,699 drawn seconds were slow (0.8 to 27.5 frames per second). The
  cause is unknown.
- It draws at half the width and height of the screen and stretches the picture, so it looks soft.
- It does not slow down on battery. Use --fps 15 or Pause to save power.
- There is no settings file. The wallpaper does not change by itself.
- Videos need much more memory: up to 250 MB with a 1920x1080 test video, measured with an earlier
  build. They keep that memory while covered. MP4 videos can stop for about 50 ms where they start
  over.
- Other live wallpaper programs should be closed first.


CHECK THE FILES
---------------
SHA256SUMS.txt lists the checksums. In PowerShell, this must show the same value:

    Get-FileHash featherwall.exe

The ZIP file has its own checksum in the .sha256 file beside it.


LICENSE
-------
FeatherWall is free and open source under the MIT license, see LICENSE.txt. THIRD-PARTY.txt names
the code of others in it. Source: https://github.com/iammsp-star/featherwalls
