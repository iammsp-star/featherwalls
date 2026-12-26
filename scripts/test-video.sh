#!/usr/bin/env bash
# Plays small test videos with the real libmpv on a private virtual X11 screen.
# Needs: libmpv-dev, ffmpeg, Xvfb, xterm, clang and ImageMagick (import, convert).
# Usage: blood build featherwall.main -o build/featherwall && scripts/test-video.sh
cd "$(dirname "$0")/.." || exit 1
BIN=$PWD/build/featherwall
TMP=$(mktemp -d)
unset WAYLAND_DISPLAY
for tool in Xvfb xterm ffmpeg clang import convert; do
    command -v $tool >/dev/null || { echo "missing tool: $tool"; exit 1; }
done
[ -x "$BIN" ] || { echo "build the app first: $BIN is missing"; exit 1; }
trap 'rm -rf "$TMP"' EXIT

FAILED=0
check() { local name=$1; shift; if "$@"; then echo "ok    $name"; else echo "FAIL  $name"; FAILED=1; fi; }
has() { grep -q -- "$2" "$1"; }
wait_for() { for _ in {1..150}; do has "$1" "$2" 2>/dev/null && return 0; sleep 0.1; done; return 1; }
ticks() { awk '{print $14 + $15}' "/proc/$1/stat"; }
uses_libmpv() { has "/proc/$1/maps" libmpv; }
fails_with() { ! "$BIN" --frames 5 "$1" >"$TMP/bad.log" 2>&1 && has "$TMP/bad.log" "$2"; }
color() { convert "$1" -format "%[fx:round(p{$2,$3}.r)] %[fx:round(p{$2,$3}.g)] %[fx:round(p{$2,$3}.b)]" info:; }

# ---- Our copy of libmpv's interface against the real one ----
# Our names get the prefix OURS_, so that both fit into one program.
sed -E 's/\b(mpv_|MPV_|FEATHERWALL_)/OURS_\1/g' desktop/video_mpv.h >"$TMP/ours.h"
{
    echo '#include <stddef.h>'
    echo '#include <mpv/client.h>'
    echo '#include <mpv/render_gl.h>'
    echo '#include "ours.h"'
    sed -n '/^#define MPV_FUNCTIONS/,/^#endif/p' desktop/video_mpv.h | sed '$d'
    grep -oE '^ +MPV_[A-Z_]+ = [0-9]+|MPV_[A-Z_]+ = [0-9]+ }' desktop/video_mpv.h | grep -oE 'MPV_[A-Z_]+' |
        sed -E 's/.*/_Static_assert((int)& == (int)OURS_&, "&");/'
    for field in mpv_event.event_id mpv_event.data mpv_event_end_file.reason mpv_event_end_file.error \
        mpv_render_param.type mpv_render_param.data mpv_opengl_init_params.get_proc_address \
        mpv_opengl_init_params.get_proc_address_ctx mpv_opengl_fbo.fbo mpv_opengl_fbo.w \
        mpv_opengl_fbo.h mpv_opengl_fbo.internal_format; do
        echo "_Static_assert(offsetof(${field/./, }) == offsetof(OURS_${field/./, }), \"$field\");"
    done
    for type in mpv_render_param mpv_opengl_init_params mpv_opengl_fbo; do
        echo "_Static_assert(sizeof($type) == sizeof(OURS_$type), \"$type\");"
    done
    echo '#define SAME(result, name, arguments) result(*check_##name) arguments = name;'
    echo 'MPV_FUNCTIONS(SAME)'
} >"$TMP/compare.c"
check "our declarations match the installed libmpv" clang -std=c11 -Werror -fsyntax-only "$TMP/compare.c"

# ---- Test videos: two seconds, blue above red, with sound ----
make_video() {
    ffmpeg -v error -y -f lavfi -i "color=red:s=640x360:r=30:d=2,drawbox=x=0:y=0:w=640:h=180:color=blue:t=fill" \
        -f lavfi -i sine=d=2 -pix_fmt yuv420p "$@"
}
make_video -c:v libx264 -c:a aac "$TMP/a.mp4" &
make_video -c:v libvpx-vp9 -deadline realtime -c:a libopus "$TMP/a.webm" &
ffmpeg -v error -y -f lavfi -i sine=d=1 -c:a aac "$TMP/sound.mp4" &
wait
printf '#EXTM3U\nhttp://127.0.0.1:9/a.mp4\n' >"$TMP/list.mp4"
{ head -c 40 "$TMP/a.mp4"; head -c 100000 /dev/urandom; } >"$TMP/damaged.mp4"

screen() {
    Xvfb -displayfd 3 -screen 0 640x360x24 -nolisten tcp 3>"$TMP/display.$1" 2>/dev/null &
    for _ in {1..100}; do [ -s "$TMP/display.$1" ] && break; sleep 0.1; done
    DISPLAY=:$(cat "$TMP/display.$1"); export DISPLAY
}

test_shader() {
    "$BIN" waves >"$TMP/shader.log" 2>&1 & PID=$!
    wait_for "$TMP/shader.log" "Linux X11"; sleep 0.5
    check "a shader does not load libmpv" [ "$(uses_libmpv $PID && echo loaded)" = "" ]
    kill $PID; wait $PID 2>/dev/null
}

test_video() {
    local kind=$1 a b n
    "$BIN" --stats --fps 30 "$TMP/a.$kind" >"$TMP/$kind.log" 2>&1 & PID=$!
    wait_for "$TMP/$kind.log" "video decoded by"
    check "$kind: libmpv is loaded" uses_libmpv $PID
    sleep 5.5 # more than two rounds
    check "$kind: 30 FPS, also where the loop starts over" \
        [ "$(grep -cE '^(29|30)\.[0-9] FPS' "$TMP/$kind.log")" -ge 4 ]
    import -window root "$TMP/$kind.png"
    check "$kind: the right way up and in color" \
        [ "$(color "$TMP/$kind.png" 600 60) $(color "$TMP/$kind.png" 600 300)" = "0 0 1 1 0 0" ]
    # Without a window manager this terminal covers the whole screen.
    xterm -geometry 200x100+0+0 >/dev/null 2>&1 & COVER=$!
    sleep 1.5
    a=$(ticks $PID); sleep 4; b=$(ticks $PID)
    check "$kind: stops decoding when covered ($((b - a)) CPU ticks in 4 s)" [ $((b - a)) -le 1 ]
    n=$(grep -c FPS "$TMP/$kind.log"); kill $COVER; sleep 2.5
    check "$kind: goes on when uncovered" [ "$(grep -c FPS "$TMP/$kind.log")" -gt "$n" ]
    kill $PID; wait $PID 2>/dev/null
}

test_bad_files() {
    check "a sound file is refused" fails_with "$TMP/sound.mp4" "could not be shown"
    check "a damaged file is refused" fails_with "$TMP/damaged.mp4" "could not be shown"
    check "a list with web addresses is refused" fails_with "$TMP/list.mp4" "not an MP4 or WebM video"
}

# Each group has a screen and a process of its own, so they can run side by side.
group() { (trap 'kill $(jobs -p) 2>/dev/null; wait 2>/dev/null' EXIT; screen "$1"; "${@:2}"; exit $FAILED); }
group shader test_shader & A=$!
group mp4 test_video mp4 & B=$!
group webm test_video webm & C=$!
group bad test_bad_files & D=$!
for job in $A $B $C $D; do wait $job || FAILED=1; done
exit $FAILED
