#!/usr/bin/env bash
# Records the desktop (Qt) player walking around Oldale Town with smooth
# graphics off and on, and makes docs/images/smooth-graphics.gif (off left,
# on right). Needs a built pokeemerald.gba, `emulator/build.sh qt`, Xvfb,
# xdotool and ffmpeg. The phone app's filter: mobile/test/smooth_shots.mjs.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:-$ROOT/build/smooth_shots}"
QT="$(find "$ROOT/build/emulator/qt" -name mgba-qt -type f | head -1)"
mkdir -p "$OUT"
addr() { grep -E "^\s+0x[0-9a-f]+\s+$1\s*$" "$ROOT/pokeemerald.map" | awk '{print $1}' | head -1; }
sed -e "s/@MB@/$(addr gNetplayMailbox)/" -e "s/@GMAIN@/$(addr gMain)/" -e "s/@CB2@/$(addr CB2_Overworld)/" \
    "$ROOT/tools/smooth_shots/walk.lua" > "$OUT/walk.lua"

export DISPLAY=:97
Xvfb :97 -screen 0 1600x1000x24 >/dev/null 2>&1 &
XVFB=$!
trap 'kill $XVFB' EXIT
sleep 1
for smooth in 0 1; do
    HOME="$OUT/home$smooth" QT_QPA_PLATFORM=xcb "$QT" -4 -C videoSync=1 -C pkxSmooth=$smooth \
        --script "$OUT/walk.lua" "$ROOT/pokeemerald.gba" >"$OUT/qt$smooth.log" 2>&1 &
    P=$!
    sleep 4
    xdotool windowmove "$(xdotool search --name '^Scripting$' | head -1)" 1700 1100
    G="$(xdotool search --name 'POKEMON EMER' | head -1)"
    xdotool windowmove "$G" 0 0 windowraise "$G" mousemove 1590 990
    sleep 9
    ffmpeg -y -loglevel error -f x11grab -draw_mouse 0 -framerate 30 -video_size 1280x662 -i :97+0,0 -t 12 "$OUT/qt$smooth.mp4"
    kill $P
    sleep 1
done
ffmpeg -y -loglevel error -ss 1.5 -t 4 -i "$OUT/qt0.mp4" -ss 1.5 -t 4 -i "$OUT/qt1.mp4" -filter_complex \
    "[0]crop=380:300:440:170[l];[1]crop=380:300:440:170[r];[l][r]hstack=inputs=2,fps=8,split[a][b];[a]palettegen=max_colors=64:stats_mode=diff[p];[b][p]paletteuse=dither=none:diff_mode=rectangle" \
    "$ROOT/docs/images/smooth-graphics.gif"
echo "docs/images/smooth-graphics.gif"
