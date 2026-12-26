#!/usr/bin/env bash
# Runs the real program on private virtual X11 screens and checks the result.
# Needs: Xvfb openbox picom xterm xdotool wmctrl xprop xwininfo xrandr and ImageMagick (import, convert, compare).
# Usage: blood build featherwall.main -o build/featherwall && scripts/test-x11.sh
cd "$(dirname "$0")/.." || exit 1
BIN=$PWD/build/featherwall
TMP=$(mktemp -d)
unset WAYLAND_DISPLAY
export BIN TMP
for tool in Xvfb openbox picom xterm xdotool wmctrl xprop xwininfo xrandr import convert compare; do
    command -v $tool >/dev/null || { echo "missing tool: $tool"; exit 1; }
done
[ -x "$BIN" ] || { echo "build the app first: $BIN is missing"; exit 1; }

check() { local name=$1; shift; if "$@"; then echo "ok    $name"; else echo "FAIL  $name"; fi; }
has() { grep -q -- "$2" "$1"; }
# Starts a private screen. Everything started in this group is stopped at its end.
screen() {
    trap 'kill $(jobs -p) 2>/dev/null; wait 2>/dev/null' EXIT
    local n=$TMP/display.$BASHPID
    Xvfb -displayfd 3 -screen 0 "$1x24" -nolisten tcp "${@:2}" 3>"$n" 2>/dev/null &
    SERVER=$!
    for _ in {1..100}; do [ -s "$n" ] && break; sleep 0.1; done
    DISPLAY=:$(cat "$n"); export DISPLAY
}
wait_for() { for _ in {1..80}; do has "$1" "$2" 2>/dev/null && return 0; sleep 0.1; done; return 1; }
ticks() { awk '{print $14 + $15}' "/proc/$1/stat"; }
wakeups() { awk '/^voluntary/{print $2}' "/proc/$1/status"; }
# One screenshot pixel as "r g b".
pixel() { convert "$1" -format "%[fx:int(255*p{$2,$3}.r)] %[fx:int(255*p{$2,$3}.g)] %[fx:int(255*p{$2,$3}.b)]" info:; }
start() { "$BIN" "${@:2}" >"$TMP/$1.log" 2>&1 & PID=$!; wait_for "$TMP/$1.log" "Linux X11"; sleep 1; }

test_desktop() {
    screen 800x600
    openbox >/dev/null 2>&1 &
    sleep 1
    xterm -geometry 40x10+100+100 >/dev/null 2>&1 &
    sleep 1
    start desktop
    local id under r g b
    id=$(xdotool search --name '^FeatherWall$' | head -1)
    xprop -id "$id" >"$TMP/props"
    check "window is marked as a desktop" has "$TMP/props" "WINDOW_TYPE_DESKTOP"
    check "window covers the screen" has <(xwininfo -id "$id") "geometry 800x600+0+0"
    import -window root "$TMP/a.png"; sleep 1; import -window root "$TMP/b.png"
    read -r r g b < <(pixel "$TMP/a.png" 600 590)
    check "hills are dark at the bottom (rgb $r $g $b)" [ "$((r < 60 && g < 50 && b > 30 && b < 80))" = 1 ]
    read -r r g b < <(pixel "$TMP/a.png" 600 300)
    check "sky is warm in the middle (rgb $r $g $b)" [ "$((r > 110 && r > b))" = 1 ]
    check "an open window stays above the wallpaper" [ "$(pixel "$TMP/a.png" 250 200)" = "255 255 255" ]
    check "the picture moves" [ "$(compare -metric AE "$TMP/a.png" "$TMP/b.png" null: 2>&1 | cut -d' ' -f1 | cut -d. -f1)" != 0 ]
    xdotool mousemove 700 500
    under=$(xdotool getmouselocation --shell | sed -n 's/WINDOW=//p')
    check "the mouse goes through the wallpaper" [ "$under" != "$id" ]
    # The virtual screen has only one size, so describe a second one first.
    local output; output=$(xrandr 2>/dev/null | awk '/ connected/{print $1; exit}')
    xrandr --newmode small 25.18 640 656 752 800 480 490 492 525 2>/dev/null
    xrandr --addmode "$output" small 2>/dev/null
    xrandr --output "$output" --mode small 2>/dev/null; sleep 1
    check "test setup: the screen really changed size" has <(xwininfo -root) "geometry 640x480"
    check "the wallpaper follows a screen size change" has <(xwininfo -id "$id") "geometry 640x480+0+0"
    check "still running after all that" kill -0 $PID
}

test_pause() {
    screen 640x360
    start pause
    local a b c d wa wb cover
    a=$(ticks $PID); sleep 3; b=$(ticks $PID)
    # Without a window manager this terminal covers the whole screen.
    xterm -geometry 200x100+0+0 >/dev/null 2>&1 & cover=$!
    sleep 2
    c=$(ticks $PID); wa=$(wakeups $PID); sleep 10; d=$(ticks $PID); wb=$(wakeups $PID)
    check "pauses when covered ($((d - c)) CPU ticks and $((wb - wa)) wake-ups in 10 s)" \
        [ "$((d - c <= 1 && wb - wa <= 2))" = 1 ]
    kill $cover; sleep 1
    c=$(ticks $PID); sleep 3; d=$(ticks $PID)
    check "resumes when uncovered ($((b - a)) ticks before, $((d - c)) after)" [ "$((d - c > 2))" = 1 ]
}

# Drawing wakes the app for every frame; pausing leaves it asleep.
frames_in_2s() { local a; a=$(wakeups "$PID"); sleep 2; echo $(($(wakeups "$PID") - a)); }
keeps_drawing() { local n; n=$(frames_in_2s); check "$1 ($n wake-ups in 2 s)" [ "$n" -gt 20 ]; }
is_paused() { local n; n=$(frames_in_2s); check "$1 ($n wake-ups in 2 s)" [ "$n" -le 2 ]; }
# A desktop with window effects, where X11 never reports the wallpaper as covered.
effects_screen() {
    screen "$1"
    openbox >/dev/null 2>&1 &
    sleep 1
    picom --config /dev/null --backend xrender >/dev/null 2>&1 &
    PICOM=$!
    sleep 1
}
open_terminal() {
    xterm -title cover -geometry 20x5+50+50 -e sleep 600 >/dev/null 2>&1 & TERMINAL=$!
    COVER=$(timeout 10 xdotool search --sync --onlyvisible --name '^cover$' | head -1)
    timeout 10 xdotool windowactivate --sync "$COVER"; sleep 0.5
}
fullscreen() { wmctrl -i -r "$COVER" -b "$1,fullscreen"; sleep 1; }

test_fullscreen() {
    effects_screen 640x360
    start fullscreen
    open_terminal
    keeps_drawing "window effects: draws behind a normal window"
    fullscreen add
    check "test setup: the effects are running" kill -0 $PICOM
    check "test setup: the window really is fullscreen" has <(xwininfo -id "$COVER") "Width: 640"
    is_paused "window effects: pauses behind a fullscreen window"
    fullscreen remove
    keeps_drawing "window effects: resumes after leaving fullscreen"
    fullscreen add
    is_paused "window effects: pauses a second time"
    xdotool set_desktop 1; sleep 1
    keeps_drawing "window effects: resumes on another workspace"
    xdotool set_desktop 0; sleep 1
    is_paused "window effects: pauses back on the first workspace"
    xdotool windowminimize "$COVER"; sleep 1
    keeps_drawing "window effects: resumes when the window is minimized"
    timeout 10 xdotool windowactivate --sync "$COVER"; sleep 1
    is_paused "window effects: pauses when the window is restored"
    kill $TERMINAL; sleep 1
    keeps_drawing "window effects: resumes when the window closes"
}

test_fullscreen_first() {
    effects_screen 640x360
    open_terminal
    fullscreen add
    start first
    is_paused "window effects: pauses if a window was already fullscreen"
}

# The virtual screen has one monitor, so this plays the window manager: it marks a window as
# active and fullscreen while the window fills only the left half, as if on one monitor of two.
test_two_monitors() {
    screen 640x360
    picom --config /dev/null --backend xrender >/dev/null 2>&1 &
    sleep 1
    start monitors
    xterm -title cover -geometry 20x5+0+0 -e sleep 600 >/dev/null 2>&1 &
    COVER=$(timeout 10 xdotool search --sync --onlyvisible --name '^cover$' | head -1)
    xdotool windowsize "$COVER" 320 360
    xprop -id "$COVER" -f _NET_WM_STATE 32a -set _NET_WM_STATE _NET_WM_STATE_FULLSCREEN
    xprop -root -f _NET_ACTIVE_WINDOW 32x -set _NET_ACTIVE_WINDOW "$COVER"
    sleep 1
    keeps_drawing "two monitors: draws while one is still visible"
    xdotool windowsize "$COVER" 640 360; sleep 1
    is_paused "two monitors: pauses when the window fills both"
}

test_fps() {
    screen 320x200
    local fps t0 ms
    for fps in 10 60; do
        t0=$(date +%s%N); "$BIN" --fps $fps --frames $((fps * 4)) >/dev/null 2>&1
        ms=$((($(date +%s%N) - t0) / 1000000))
        check "$fps fps is kept: 4 seconds of frames took $ms ms" [ "$((ms > 3850 && ms < 5000))" = 1 ]
    done
}

# expect NAME EXIT_CODE TEXT command...
expect() {
    local name=$1 code=$2 text=$3 out got; shift 3
    out=$(timeout 15 "$@" 2>&1); got=$?
    if [ $got = "$code" ] && [[ $out == *"$text"* && $out != *"blood trap"* && $out != *"blood failure"* ]]; then
        echo "ok    $name"
    else
        echo "FAIL  $name (exit $got): $out"
    fi
}

test_errors() {
    screen 320x200
    printf 'void main() {\n  gl_FragColor = nonsense;\n}\n' >"$TMP/bad.frag"
    printf '#version 330\nvoid main() {}\n' >"$TMP/version.frag"
    printf 'float f() { return 1.0; }\n' >"$TMP/nomain.frag"
    printf 'void main() { gl_FragColor = vec4(1.0); }' >"$TMP/good.frag"
    head -c 5000 /dev/urandom >"$TMP/random.frag"
    head -c 300000 /dev/zero | tr '\0' ' ' >"$TMP/big.frag"
    mkfifo "$TMP/pipe.frag"
    cp "$TMP/good.frag" "$TMP/caf"$'\xe9'".frag"
    expect "a user's own wallpaper works" 0 "Linux X11" "$BIN" --frames 3 "$TMP/good.frag"
    expect "a shader mistake names line 2" 1 ":2(" "$BIN" "$TMP/bad.frag"
    expect "#version line" 1 "remove the #version" "$BIN" "$TMP/version.frag"
    expect "shader without main" 1 "shader has an error" "$BIN" "$TMP/nomain.frag"
    expect "random bytes" 1 "not a text file" "$BIN" "$TMP/random.frag"
    expect "huge file" 1 "larger than" "$BIN" "$TMP/big.frag"
    expect "named pipe" 1 "not a normal file" "$BIN" "$TMP/pipe.frag"
    expect "folder" 1 "folder" "$BIN" "$TMP"
    expect "missing file" 1 "no such file" "$BIN" "$TMP/none.frag"
    expect "file name that is not UTF-8" 1 "no such file" "$BIN" "$TMP/caf"$'\xe9'".frag"
    expect "bad option" 2 "--what" "$BIN" --what
    expect "too many frames per second" 2 "from 1 to 60" "$BIN" --fps 500
    expect "no desktop" 1 "DISPLAY is not set" env -u DISPLAY "$BIN"
    expect "wrong display" 1 "cannot connect" env DISPLAY=:98765 "$BIN"
    expect "Wayland" 1 "Wayland is not supported yet" env WAYLAND_DISPLAY=wayland-0 "$BIN"
    expect "closed output" 0 "" bash -c '"$BIN" --frames 2 >&- 2>&-'
    start window; xdotool search --name '^FeatherWall$' windowclose; sleep 1
    check "window closed by another program gives an error" has "$TMP/window.log" "closed by another program"
    start server; kill $SERVER; wait $PID; local code=$?
    check "stops by itself when the desktop goes away (exit $code)" [ $code -lt 100 ]
}

test_no_opengl() {
    screen 320x200 -extension GLX
    expect "screen without OpenGL" 1 "cannot show OpenGL" "$BIN" --frames 3
    [ "$(id -u)" = 0 ] || { echo "skip  missing-library tests need root"; return; }
    local lib want
    for lib in libX11.so.6 libGL.so.1; do
        [ $lib = libGL.so.1 ] && want="no OpenGL driver is installed" || want="X11 library is missing"
        # Hides the library from this one command only.
        expect "without $lib" 1 "$want" unshare -m bash -c \
            'mount --bind /dev/null "$(ldconfig -p | awk -v l="$1" "\$1 == l {print \$NF; exit}")" && exec "$BIN"' _ $lib
    done
}

for t in desktop pause fullscreen fullscreen_first two_monitors fps errors no_opengl; do
    ("test_$t") >"$TMP/result.$t" 2>&1 &
done
wait
cat "$TMP"/result.*
echo "Screenshots and logs: $TMP"
! grep -q '^FAIL' "$TMP"/result.*
