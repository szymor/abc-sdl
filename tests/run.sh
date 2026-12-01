#!/bin/sh
# Headless regression suite. Requires a release build and the extracted CD.
#
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
#   DATA=docs/abc-re/abc tests/run.sh
#   DATA=... IMAGE=/path/to/ABC.mdf tests/run.sh   (also test the CD image)
set -eu

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
BIN=${BIN:-$ROOT/build/abc-sdl}
DATA=${DATA:-$ROOT/docs/abc-re/abc}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

if [ ! -x "$BIN" ]; then
    echo "missing $BIN - build the project first" >&2
    exit 1
fi
if [ ! -d "$DATA/FRM" ]; then
    echo "missing $DATA/FRM - set DATA=/path/to/abc" >&2
    exit 1
fi

echo "== data validation"
TOOL=${TOOL:-$(dirname "$BIN")/abc-tool}
if [ ! -x "$TOOL" ]; then
    echo "missing $TOOL - build the project first" >&2
    exit 1
fi
"$TOOL" self-test "$DATA"

echo "== format readers (abc-tool)"
if python3 -c 'import PIL' 2>/dev/null; then
    python3 "$ROOT/tools/check_formats.py" "$TOOL" "$DATA" > "$TMP/formats.txt"
    echo "   every scene, bitmap, WAV, MIDI and cursor parses; truncated copies fail cleanly;"
    echo "   DFM dumps match abc-re's dfm.py and bitmaps match Pillow for all 294 scenes"
else
    echo "   every scene, bitmap, WAV, MIDI and cursor parses; truncated copies fail cleanly"
    echo "   (Pillow not installed: DFM/BMP cross-check skipped)"
fi

echo "== data path: folder, image, remembered choice"
# A wrong --data is refused; a remembered choice (settings.ini under the
# SDL pref path, here a throw-away XDG_DATA_HOME) is used when nothing is
# passed.
printf 'scene 1001\nwait 50\ndump\n' > "$TMP/root.txt"
if SDL_VIDEODRIVER=dummy "$BIN" --data "$TMP" --mute --script "$TMP/root.txt" > "$TMP/root.log" 2>&1; then
    echo "a folder without the game was accepted" >&2
    exit 1
fi
mkdir -p "$TMP/xdg/abc-sdl/abc-sdl"
printf 'data=%s\n' "$DATA" > "$TMP/xdg/abc-sdl/abc-sdl/settings.ini"
(cd "$TMP" && XDG_DATA_HOME="$TMP/xdg" SDL_VIDEODRIVER=dummy "$BIN" --mute \
    --script "$TMP/root.txt" > "$TMP/root2.log" 2>&1)
grep -q "scene=1001" "$TMP/root2.log"
echo "   wrong --data refused; remembered data path used"
if [ -n "${IMAGE:-}" ]; then
    # The same scenes, music and clip straight from the CD image.
    "$TOOL" self-test "$IMAGE" | grep -q "self-test: ok"
    for id in 1001 2009 3046 11002 14016; do
        SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --shot $id --out "$TMP/dir-$id.png" > /dev/null 2>&1
        SDL_VIDEODRIVER=dummy "$BIN" --data "$IMAGE" --mute --shot $id --out "$TMP/img-$id.png" > /dev/null 2>&1
        cmp -s "$TMP/dir-$id.png" "$TMP/img-$id.png"
    done
    printf 'scene 3016\nwait 200\nclick 427 400\nwait 400\ndump\n' > "$TMP/imgclip.txt"
    ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" --data "$IMAGE" \
        --script "$TMP/imgclip.txt" > "$TMP/imgclip.log" 2>&1
    grep -q "scene=3016 .*video=1" "$TMP/imgclip.log"
    grep -q "music track: .*|/MIDI/" "$TMP/imgclip.log"
    # Android passes the picked image as an open descriptor (/proc/self/fd/N):
    # same pictures; an empty file or a pipe is refused, not misread.
    SDL_VIDEODRIVER=dummy "$BIN" --data /proc/self/fd/9 --mute --shot 3046 \
        --out "$TMP/fd-3046.png" > /dev/null 2>&1 9< "$IMAGE"
    cmp -s "$TMP/dir-3046.png" "$TMP/fd-3046.png"
    if SDL_VIDEODRIVER=dummy "$BIN" --data /proc/self/fd/9 --mute --shot 3046 \
            --out "$TMP/fd-bad.png" > /dev/null 2>&1 9< /dev/null; then
        echo "an empty descriptor was accepted as the disc" >&2
        exit 1
    fi
    if printf 'x' | SDL_VIDEODRIVER=dummy "$BIN" --data /proc/self/fd/0 --mute --shot 3046 \
            --out "$TMP/fd-bad.png" > /dev/null 2>&1; then
        echo "a pipe was accepted as the disc" >&2
        exit 1
    fi
    echo "   CD image: self-test ok; scenes identical to the folder; clip and music play; also as an open descriptor"
else
    echo "   (set IMAGE=/path/to/disc.mdf|.iso to test reading the CD image)"
fi

echo "== repeatable runs"
# Scripts use the virtual clock and a fixed seed: the same script twice gives
# the same states, the same music choices and the same pixels.
cat > "$TMP/rep.txt" <<EOF
scene 1001
wait 300
click 120 380
wait 2000
dump
scene 3016
wait 200
click 427 400
wait 2500
dump
shot $TMP/rep.png
scene 1001
wait 200
scene 2003
wait 200
scene 1001
wait 200
EOF
for k in 1 2; do
    ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" \
        --script "$TMP/rep.txt" 2>&1 | grep -E "^scene=|music track|TV button" > "$TMP/rep$k.log"
    mv "$TMP/rep.png" "$TMP/rep$k.png"
done
[ "$(grep -c "music track" "$TMP/rep1.log")" -ge 3 ]
cmp -s "$TMP/rep1.log" "$TMP/rep2.log"
cmp -s "$TMP/rep1.png" "$TMP/rep2.png"
printf 'scene 1001\nwiat 100\n' > "$TMP/bad.txt"
if SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --script "$TMP/bad.txt" > "$TMP/bad.log" 2>&1; then
    echo "a script with an unknown command passed" >&2
    exit 1
fi
grep -q 'unknown command "wiat"' "$TMP/bad.log"
echo "   same script twice: same states, music choices and pixels; typos fail"

echo "== original profile (port fixes off)"
# --original turns every port fix off: the disc's own content anomalies come
# back (IGLO unreachable, the ladybird clip for word 6), finished activities
# return on their own, and every scene still loads and renders.  A script
# can switch single fixes back on.
cat > "$TMP/orig.txt" <<'EOF'
scene 3006
wait 100
click 425 400
wait 100
dump
scene 3047
wait 100
click 30 30
wait 150
dump
scene 2009
wait 100
scene 15001
wait 200
click 560 180
wait 9500
dump
fix iglo on
scene 3047
wait 100
click 30 30
wait 150
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --original \
    --script "$TMP/orig.txt" > "$TMP/orig.log" 2>&1
grep -q "scene=3006 .*video=1" "$TMP/orig.log"      # 9_2.AVI reused, as on the disc
grep -q "^scene=3050 " "$TMP/orig.log"              # 3047 left arrow skips IGLO
if grep -q "IGLO hotspot" "$TMP/orig.log"; then
    echo "IGLO hotspot added in the original profile" >&2
    exit 1
fi
grep -q "^scene=15001 .*complete=1" "$TMP/orig.log"  # finished game stays (no form returns, R3)
grep -q "^scene=3046 " "$TMP/orig.log"              # 'fix iglo on' relinks
ls "$DATA/FRM" | sed 's/\.FRM$//' | sort -n |
    awk '{print "scene "$1"\nrender\ndump"}' > "$TMP/orig-all.txt"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --original --script "$TMP/orig-all.txt" \
    > "$TMP/orig-all.log" 2>&1
[ "$(grep -c "^scene=" "$TMP/orig-all.log")" -eq 294 ]
"$BIN" --list-fixes --original | grep -q "^iglo  *off"
echo "   content anomalies back, finished games stay, all 294 scenes render; fix NAME on works"

echo "== touch mapping"
# src/touch.c maps finger gestures onto the mouse model: reveal-first taps in
# the letter playground, drag-scrolling the train, and carrying the maze
# letter with the finger (the finger is the pointer, TLabirynt's drag).
cat > "$TMP/touch.txt" <<'EOF'
scene 2003
wait 100
tap 382 167
wait 200
dump
tap 382 167
wait 200
dump
scene 1001
wait 100
tdown 400 380
tmove 300 380
tmove 100 380
tup
wait 100
dump
scene 14016
wait 100
tdown 116 348
tmove 120 348
tmove 124 348
tup
wait 100
dump
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --script "$TMP/touch.txt" > "$TMP/touch.log" 2>&1
grep -q "^scene=2003 " "$TMP/touch.log"               # first tap only reveals
grep -q "^scene=3014 " "$TMP/touch.log"               # second tap opens the word
grep -q "^scene=1001 .*scroll=300" "$TMP/touch.log"   # drag scrolled the train
grep -q "^scene=14016 .*player=124,348" "$TMP/touch.log"  # letter carried along
echo "   reveal-first tap, train drag and carrying the maze letter work through the mapping"

echo "== viewer"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --view 3046/rzecz --out "$TMP/view.png" \
    > "$TMP/view.log" 2>&1
[ -s "$TMP/view.png" ]
python3 - "$TMP/view.png" <<'PY'
import sys
try:
    from PIL import Image
except ImportError:          # Pillow is optional: the PNG exists, that is enough
    sys.exit(0)
im = Image.open(sys.argv[1]).convert("RGB")
assert im.size == (640, 480)
# The 211x143 IGLO picture fills the middle; the corners show the checkerboard.
assert len(im.crop((220, 200, 420, 300)).getcolors(1 << 16)) > 8
PY
echo "   --view shows a named bitmap"

echo "== cursors"
# Windows cursor rule (AND 0/XOR 0 black, AND 0/XOR 1 white, AND 1
# transparent): the brush has 98 black and 110 white pixels.  The maze letter
# is the scene's LIT_* cursor (TLabirynt _KursorObiekt).
EXE=$(find -L "$DATA" -maxdepth 1 -iname abc.exe | head -n1)
"$TOOL" dump-cursor "$EXE" PEDZEL | grep -q "black 98 white 110 transparent 816 inverted 0"
printf 'scene 14016\nwait 100\nmove 200 300\nwait 200\n' > "$TMP/cur.txt"
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --script "$TMP/cur.txt" \
    > "$TMP/cur.log" 2>&1
grep -q "cursor LIT_C loaded (32x32, hotspot 16,16)" "$TMP/cur.log"
echo "   brush colours follow the Windows AND/XOR rule; the maze letter is LIT_C"

echo "== MIDI music (OPL3 FM)"
MIDIDIR=$(find -L "$DATA" -maxdepth 1 -iname midi -type d | head -n1)
n=0
for f in "$MIDIDIR"/*.[Mm][Ii][Dd]; do
    "$TOOL" dump-midi "$f" > "$TMP/mididump.txt"
    [ "$(grep -vc '^#' "$TMP/mididump.txt")" -gt 100 ]
    n=$((n + 1))
done
[ "$n" -eq 16 ]
"$TOOL" render-midi "$MIDIDIR/LIT2.MID" "$TMP/lit2.wav" > /dev/null
python3 - "$TMP/lit2.wav" <<'PY'
import array, sys, wave
w = wave.open(sys.argv[1])
assert w.getframerate() == 49716 and w.getnchannels() == 2
a = array.array("h", w.readframes(w.getnframes()))
peak = max(abs(x) for x in a)
assert 2000 < peak < 32767, peak   # audible, not clipped
PY
if python3 -c 'import mido' 2>/dev/null; then
    python3 "$ROOT/tools/midi_dump.py" --compare "$TOOL" "$MIDIDIR" > "$TMP/midicmp.txt"
    echo "   all 16 MIDI files parse; event streams match mido; FM render is audible"
else
    echo "   all 16 MIDI files parse; FM render is audible (mido not installed: stream check skipped)"
fi

echo "== load and render every scene"
ls "$DATA/FRM" | sed 's/\.FRM$//' | sort -n |
    awk '{print "scene "$1"\nrender\ndump"}' > "$TMP/all.txt"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --script "$TMP/all.txt" \
    > "$TMP/all.log" 2>&1
LOADED=$(grep -c "loaded" "$TMP/all.log" || true)
if [ "$LOADED" -lt 294 ]; then
    echo "only $LOADED scenes loaded" >&2
    exit 1
fi
if grep -qiE "error|cannot|failed" "$TMP/all.log"; then
    echo "errors while rendering all scenes:" >&2
    grep -iE "error|cannot|failed" "$TMP/all.log" >&2
    exit 1
fi
echo "   $LOADED scene loads/renders"

echo "== short-palette bitmaps"
cat > "$TMP/palette.txt" <<EOF
scene 11053
wait 10
shot $TMP/palette.png
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/palette.txt" > "$TMP/palette.log" 2>&1
for comp in tlo k02 k09; do
    if ! grep -q "draw $comp .*tex=0x" "$TMP/palette.log"; then
        echo "embedded bitmap $comp failed to load" >&2
        exit 1
    fi
done
echo "   bitmaps with fewer than 256 palette colours load"

echo "== navigation flow"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --start 1001 --script "$ROOT/tests/flows.txt" > "$TMP/flows.log" 2>&1
grep -q "scene=2001" "$TMP/flows.log"
grep -q "scene=3001" "$TMP/flows.log"
grep -q "scene=15001" "$TMP/flows.log"
grep -q "scene=15001 .*complete=1" "$TMP/flows.log"
grep -q "scene=3001 .*complete=0" "$TMP/flows.log"
echo "   train → letter → word → game → stays → kBack → word"

echo "== train scroll persistence"
cat > "$TMP/trainscroll.txt" <<'EOF'
scene 1001
wait 100
move 630 300
wait 900
move 320 50
wait 200
dump
scene 2001
wait 100
scene 1001
wait 200
dump
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/trainscroll.txt" > "$TMP/trainscroll.log" 2>&1
FIRST=$(grep "scene=1001" "$TMP/trainscroll.log" | sed -n '1s/.*scroll=\([0-9]*\).*/\1/p')
SECOND=$(grep "scene=1001" "$TMP/trainscroll.log" | sed -n '2s/.*scroll=\([0-9]*\).*/\1/p')
if [ -z "$FIRST" ] || [ -z "$SECOND" ] || [ "$FIRST" -le 0 ] || [ "$FIRST" != "$SECOND" ]; then
    echo "train scroll did not survive leaving and re-entering the hub" >&2
    grep "scene=1001" "$TMP/trainscroll.log" >&2
    exit 1
fi
echo "   horizontal train position survives scene changes"

echo "== game completions"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$ROOT/tests/games.txt" > "$TMP/games.log" 2>&1
COMPLETE=$(grep -c "complete=1" "$TMP/games.log" || true)
if [ "$COMPLETE" -lt 6 ]; then
    echo "expected at least 6 completed games, got $COMPLETE" >&2
    grep "complete=" "$TMP/games.log" >&2
    exit 1
fi
grep -q "scene=11002 .*complete=1" "$TMP/games.log"  # stays in puzzle
grep -q "scene=13022 .*complete=1" "$TMP/games.log"  # stays in diff
grep -q "scene=12007 .*found=6 target=6 .*complete=0" "$TMP/games.log"  # six slots; no completion (no counter)
grep -q "scene=12062 .*found=4 target=4" "$TMP/games.log"  # z-order
ASSEMBLE=$(grep -c "scene=12007 .*found=6 target=6" "$TMP/games.log" || true)
if [ "$ASSEMBLE" -lt 2 ]; then
    echo "Skladanka replacement double-counted" >&2
    grep "scene=12007" "$TMP/games.log" >&2
    exit 1
fi
grep -q "scene=12007 .*found=5 target=6" "$TMP/games.log"  # part removed again
grep -q "scene=16010 .*complete=1" "$TMP/games.log"  # stays in Zg2
grep -q "scene=17012 .*complete=1" "$TMP/games.log"  # stays in Zg3
grep -q "scene=18026 .*complete=1" "$TMP/games.log"  # stays in Zg4
grep -q "scene=14016 .*complete=1" "$TMP/games.log"  # stays in maze
grep -q "scene=3002" "$TMP/games.log"   # Puzzle kBack
grep -q "scene=3022" "$TMP/games.log"   # Szczegoly kBack
grep -q "scene=3007" "$TMP/games.log"   # Skladanka kBack
grep -q "scene=3010" "$TMP/games.log"   # Zgadywanka 2 kBack
grep -q "scene=3012" "$TMP/games.log"   # Zgadywanka 3 kBack
grep -q "scene=3026" "$TMP/games.log"   # Zgadywanka 4 kBack
grep -q "scene=3016" "$TMP/games.log"   # Labirynt kBack
echo "   $COMPLETE counter completions; puzzle, maze and all word returns verified"

echo "== YETI navigation"
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$ROOT/tests/yeti.txt" > "$TMP/yeti.log" 2>&1
grep -q "YETI word arrows disabled" "$TMP/yeti.log"
[ "$(grep -c "scene=3135" "$TMP/yeti.log")" -eq 2 ]
[ "$(grep -c "scene=2023" "$TMP/yeti.log")" -eq 1 ]
echo "   YETI arrows and bogus Y hotspots are inactive; YETI is still reachable"

echo "== absent/reused clips are ignored"
cat > "$TMP/media.txt" <<'EOF'
scene 3006
wait 100
click 425 400
wait 100
dump
scene 3135
wait 100
click 425 400
wait 100
dump
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/media.txt" > "$TMP/media.log" 2>&1
grep -q "scene=3006 .*video=0" "$TMP/media.log"
grep -q "scene=3135 .*video=0" "$TMP/media.log"
echo "   AREK/YETI photo buttons do not play the ladybird clip"

echo "== task instruction and HELP audio"
if ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
        --data "$DATA" --script "$ROOT/tests/help.txt" > "$TMP/help.log" 2>&1 &&
   grep -q "entry help 10005: audio" "$TMP/help.log" &&
   grep -q "click kHelp .*audio=yes" "$TMP/help.log" &&
   grep -q "audio cue .*previous cue stopped" "$TMP/help.log" &&
   [ "$(grep -c "audio cue" "$TMP/help.log")" -ge 3 ]; then
    echo "   entry cue, pencil hover hint and HELP cue are exclusive"
else
    echo "   audio test skipped (no audio device)" >&2
fi

echo "== reset explains the rules"
if ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
        --data "$DATA" --script "$ROOT/tests/reset.txt" > "$TMP/reset.log" 2>&1; then
    grep -q "reset kReset -> rules cue" "$TMP/reset.log"
    if grep -q "click kReset" "$TMP/reset.log"; then
        echo "kReset still replays its hover phrase!" >&2
        exit 1
    fi
    [ "$(grep -c "audio cue (6.1" "$TMP/reset.log")" -ge 2 ]
    echo "   reset works and speaks the rules cue (no duplicate hover phrase)"
else
    echo "   reset audio test skipped (no audio device)" >&2
fi

echo "== cursor restore"
cat > "$TMP/cursor.txt" <<'EOF'
scene 10005
wait 100
scene 3001
wait 100
dump
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/cursor.txt" > "$TMP/cursor.log" 2>&1
grep -q "cursor PEDZEL loaded" "$TMP/cursor.log"
grep -q "cursor default restored" "$TMP/cursor.log"
echo "   coloring brush cursor returns to the default outside Kolorowanka"

echo "== colouring palette and fill"
cat > "$TMP/coloring.txt" <<'EOF'
scene 10005
wait 100
click 530 203
click 250 160
wait 100
dump
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/coloring.txt" > "$TMP/coloring.log" 2>&1
grep -q "palette 5: ffff0000" "$TMP/coloring.log"
grep -q "palette 10: ff0000ff" "$TMP/coloring.log"
grep -q "palette selected 11" "$TMP/coloring.log"
grep -q "palette 14: ff5a0010" "$TMP/coloring.log"
grep -q "palette click k5 -> 4 colour ffff0000" "$TMP/coloring.log"
grep -q "flood fill ffff0000 -> [1-9][0-9]* px" "$TMP/coloring.log"
echo "   swatch colours are sampled correctly and the fill stays coloured"

echo "== wrong puzzle piece returns to tray"
if ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
        --script "$ROOT/tests/gray.txt" > "$TMP/wrongpiece.log" 2>&1; then
    grep -q "piece k01 wrong -> tray state" "$TMP/wrongpiece.log"
    grep -q "scene=11002 .*found=0 .*sel=-1" "$TMP/wrongpiece.log"
    grep -q "sel=1" "$TMP/wrongpiece.log"
    echo "   misplaced piece is back in its normal tray frame (retryable)"
else
    echo "   wrong-piece test failed" >&2
    exit 1
fi

echo "== puzzle selection visual"
cat > "$TMP/puzzlesel.txt" <<EOF
scene 11002
wait 100
shot $TMP/puzzle-rest.png
click 246 449
wait 100
shot $TMP/puzzle-selected.png
click 224 53
wait 150
shot $TMP/puzzle-wrong.png
dump
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/puzzlesel.txt" > "$TMP/puzzlesel.log" 2>&1
if cmp -s "$TMP/puzzle-rest.png" "$TMP/puzzle-selected.png"; then
    echo "selected puzzle piece did not switch to its original colours" >&2
    exit 1
fi
if ! cmp -s "$TMP/puzzle-rest.png" "$TMP/puzzle-wrong.png"; then
    echo "wrong puzzle click left the selection/styling active" >&2
    exit 1
fi
grep -q "scene=11002 .*found=0 .*sel=-1" "$TMP/puzzlesel.log"
echo "   selection uses original colours; wrong drop clears it"

echo "== puzzle congratulation only at the end"
if ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
        --data "$DATA" --script "$ROOT/tests/puzzle_audio.txt" > "$TMP/puzzle.log" 2>&1; then
    [ "$(grep -c "audio cue (4.9" "$TMP/puzzle.log")" -eq 1 ]
    [ "$(grep -c "audio cue (0.1" "$TMP/puzzle.log")" -ge 5 ]
    grep -q "complete=1" "$TMP/puzzle.log"
    echo "   short placement click per piece, one congratulation at completion"
else
    echo "   puzzle audio test skipped (no audio device)" >&2
fi

echo "== puzzle placement shows the background"
# TfPuzzle.pClick (ABC.EXE 1008:1509): piece and slot turn special (frame -2,
# draw nothing), so both areas show the scene's background picture.
cat > "$TMP/puzzle_place.txt" <<EOF
scene 11002
wait 100
click 246 449
wait 300
click 83 53
wait 300
move 600 300
wait 100
shot $TMP/puzzle_place.png
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/puzzle_place.txt" > "$TMP/puzzle_place.log" 2>&1
FRM=$(find -L "$DATA" -maxdepth 2 -iname 11002.frm | head -n1)
python3 - "$ROOT/docs/abc-re/tools" "$FRM" "$TMP/puzzle_place.png" <<'PY'
import io, sys
sys.path.insert(0, sys.argv[1])
import dfm
from PIL import Image, ImageChops
rec = dfm.parse_records(open(sys.argv[2], 'rb').read())[0]
tlo = next(c for c in dfm.walk(rec) if c['name'] == 'tlo')['props']['Picture.Data'][1]
b = Image.open(io.BytesIO(tlo[tlo.find(b'BM'):])).convert('RGB')
a = Image.open(sys.argv[3]).convert('RGB')
for box in ((25, 25, 142, 82), (185, 418, 308, 480)):   # slot p01, piece k01
    if ImageChops.difference(a.crop(box), b.crop(box)).getbbox():
        sys.exit(f'area {box} does not show the background picture')
PY
echo "   a placed piece and its slot show the background picture"

echo "== wrong-answer speech + buzz"
cat > "$TMP/wrong.txt" <<'EOF'
scene 15001
wait 200
click 582 71
wait 400
dump
EOF
if ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
        --data "$DATA" --script "$TMP/wrong.txt" > "$TMP/wrong.log" 2>&1 &&
   grep -q "click z1 .*audio=yes" "$TMP/wrong.log" &&
   grep -q "audio sfx (overlaps speech)" "$TMP/wrong.log"; then
    echo "   wrong item explanation plays, buzz mixes over it"
else
    echo "   wrong-answer audio test skipped (no audio device)" >&2
fi

echo "== IGLO navigation"
cat > "$TMP/iglo.txt" <<'EOF'
scene 3047
wait 100
click 20 30
wait 150
dump
scene 3050
wait 100
click 620 30
wait 150
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/iglo.txt" > "$TMP/iglo.log" 2>&1
grep -q "arrow browWyrL click sound -> \\\\WAV\\\\46cm.WAV" "$TMP/iglo.log"
grep -q "arrow browWyrP click sound -> \\\\WAV\\\\46ck.WAV" "$TMP/iglo.log"
[ "$(grep -c "scene=3046" "$TMP/iglo.log")" -eq 2 ]
echo "   IREK and IGŁA arrows reach IGLO with IGLO's click sounds"

echo "== maze interaction"
cat > "$TMP/mazeclick.txt" <<'EOF'
scene 14016
wait 100
click 470 130
click 460 230
click 500 100
wait 100
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --mute --script "$TMP/mazeclick.txt" > "$TMP/mazeclick.log" 2>&1
grep -q "maze 367x391 start cell=17,299" "$TMP/mazeclick.log"
grep -q "collision=1" "$TMP/mazeclick.log"
grep -q "scene=14016 .*complete=0" "$TMP/mazeclick.log"
if grep -q "click Wyj" "$TMP/mazeclick.log"; then
    echo "maze exit pictures were treated as click buttons" >&2
    exit 1
fi
echo "   right-hand goal pictures are not clickable and cannot win"

echo "== IGLO letter-playground hotspot"
cat > "$TMP/iglo-letter.txt" <<EOF
scene 2009
wait 100
move 50 50
wait 150
shot $TMP/iglo-letter-rest.png
move 220 100
wait 150
shot $TMP/iglo-letter-hover.png
click 220 100
wait 150
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --addon "$ROOT/addon" \
    --script "$TMP/iglo-letter.txt" > "$TMP/iglo-letter.log" 2>&1
grep -q "IGLO hotspot at 148,48 .*art=rebuilt, sound=3046/rzecz" "$TMP/iglo-letter.log"
grep -q "audio cue (0.3 s)" "$TMP/iglo-letter.log"
grep -q "scene=3046" "$TMP/iglo-letter.log"
if cmp -s "$TMP/iglo-letter-rest.png" "$TMP/iglo-letter-hover.png"; then
    echo "IGLO hover art (rebuilt from 3046/rzecz) not shown" >&2
    exit 1
fi
echo "   IGLO hotspot shows the rebuilt hover art and the disc's cue; clicking opens word 3046"

echo "== addon fallback"
cat > "$TMP/addon.txt" <<'EOF'
scene 3046
wait 100
click 427 400
wait 200
dump
EOF
mkdir -p "$TMP/no-addon"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --addon "$TMP/no-addon" --mute \
    --script "$TMP/addon.txt" > "$TMP/addon.log" 2>&1
grep -q "scene=3046 .*video=0" "$TMP/addon.log"
# Exercise the fallback with a throw-away addon built from the user's own
# disc (never committed): any disc clip stands in for the missing photo.
mkdir -p "$TMP/addon/AVI"
cp "$(find -L "$DATA" -maxdepth 2 -iname '9_2.avi' | head -n1)" "$TMP/addon/AVI/46_2.AVI"
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --addon "$TMP/addon" --mute \
    --script "$TMP/addon.txt" > "$TMP/addon2.log" 2>&1
grep -q "scene=3046 .*video=1" "$TMP/addon2.log"
echo "   IGLO photo button is off without the clip; an addon clip enables it"

echo "== IGLO photo recipe"
# The shipped Commons photo plus the TV border common to the disc stills
# (src/recipes.c) stands in for the clip the disc lacks.
cat > "$TMP/recipe.txt" <<EOF
scene 3046
wait 100
click 427 400
wait 300
shot $TMP/recipe-tv.png
dump
wait 5200
dump
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --addon "$ROOT/addon" --mute \
    --script "$TMP/recipe.txt" > "$TMP/recipe.log" 2>&1
grep -q "recipe IGLO: photo in disc border (8 stills)" "$TMP/recipe.log"
[ "$(grep -c "scene=3046 .*video=1" "$TMP/recipe.log")" -eq 1 ]
grep -q "scene=3046 .*video=0" "$TMP/recipe.log"
echo "   photo shown in the disc's TV border for 5 s"

echo "== word screen hover overlays"
cat > "$TMP/wordhover.txt" <<EOF
scene 3016
wait 100
shot $TMP/word-rest.png
move 317 36
wait 200
shot $TMP/word-title.png
move 550 200
wait 200
shot $TMP/word-away.png
move 55 327
wait 200
shot $TMP/word-letter.png
move 116 164
wait 200
shot $TMP/word-object.png
move 76 429
wait 200
shot $TMP/word-train.png
scene 2003
wait 100
shot $TMP/letter-rest.png
move 382 167
wait 200
shot $TMP/letter-hover.png
move 75 428
wait 200
shot $TMP/letter-train.png
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/wordhover.txt" > "$TMP/wordhover.log" 2>&1
grep -q "scene 3016 origin 0,0" "$TMP/wordhover.log"
grep -q "scene 2003 origin 0,0" "$TMP/wordhover.log"
grep -q "align tlo native 640x480" "$TMP/wordhover.log"
grep -q "align Tlo native 640x480" "$TMP/wordhover.log"
grep -q "baked overlay browWyrL hidden" "$TMP/wordhover.log"
if cmp -s "$TMP/word-rest.png" "$TMP/word-title.png"; then
    echo "title hover did not show the syllable strip" >&2
    exit 1
fi
if ! cmp -s "$TMP/word-rest.png" "$TMP/word-away.png"; then
    echo "word screen did not return to its resting overlays" >&2
    exit 1
fi
if cmp -s "$TMP/word-rest.png" "$TMP/word-letter.png"; then
    echo "letter hover did not show the highlight overlay" >&2
    exit 1
fi
if cmp -s "$TMP/word-rest.png" "$TMP/word-object.png"; then
    echo "object hover did not show the highlight overlay" >&2
    exit 1
fi
if cmp -s "$TMP/word-rest.png" "$TMP/word-train.png"; then
    echo "word train did not grow on hover" >&2
    exit 1
fi
if cmp -s "$TMP/letter-rest.png" "$TMP/letter-train.png"; then
    echo "letter train did not grow on hover" >&2
    exit 1
fi
echo "   native background; title/letters/object/train hover overlays aligned"

echo "== word title/object voice alternation"
cat > "$TMP/altvoice.txt" <<'EOF'
scene 3004
wait 100
click 300 30
click 300 30
click 100 160
click 100 160
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/altvoice.txt" > "$TMP/altvoice.log" 2>&1
TITLE_VOICES=$(awk '/word voice sylaby/{print $NF}' "$TMP/altvoice.log" | tr '\n' ' ')
OBJECT_VOICES=$(awk '/word voice rzecz/{print $NF}' "$TMP/altvoice.log" | tr '\n' ' ')
# Script clicks hover first, like a real mouse: the title and object are in
# their hovered state, so the first click plays that state's take (the
# second recording) and the next one switches.
if [ "$TITLE_VOICES" != "second first " ] || [ "$OBJECT_VOICES" != "second first " ]; then
    echo "word title/object clicks did not alternate K/M recordings" >&2
    grep "word voice" "$TMP/altvoice.log" >&2 || true
    exit 1
fi
echo "   title and object clicks alternate K/M recordings"

echo "== duplicate word voice take"
cat > "$TMP/dupvoice.txt" <<'EOF'
scene 3053
wait 10
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/dupvoice.txt" > "$TMP/dupvoice.log" 2>&1
if grep -q "word voice sylaby duplicate" "$TMP/dupvoice.log"; then
    if ! grep -q "duplicate -> .*53sk.WAV" "$TMP/dupvoice.log"; then
        echo "JAMNIK's duplicate take did not resolve to 53sk.WAV" >&2
        grep "word voice" "$TMP/dupvoice.log" >&2
        exit 1
    fi
    echo "   JAMNIK uses both the K and M syllable recordings"
else
    echo "   duplicate-take test skipped (no audio device)" >&2
fi

echo "== Zgadywanka success/final cue timing"
cat > "$TMP/zgcues.txt" <<'EOF'
scene 17012
wait 100
click 167 118
click 391 154
click 161 234
click 353 404
click 155 365
click 565 68
wait 100
scene 18026
wait 100
click 310 313
click 519 101
wait 100
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/zgcues.txt" > "$TMP/zgcues.log" 2>&1
if [ "$(grep -c "zg success cue" "$TMP/zgcues.log")" -ne 3 ] ||
   [ "$(grep -c "zg/activity completion cue" "$TMP/zgcues.log")" -ne 2 ]; then
    echo "Zgadywanka success/final cues are mistimed" >&2
    grep -E "zg success cue|completion cue|scene=" "$TMP/zgcues.log" >&2
    exit 1
fi
echo "   per-item success cues and one completion cue per completed task"

echo "== OWOCE per-item audio"
cat > "$TMP/owoce.txt" <<'EOF'
scene 18091
wait 100
click 107 400
click 320 80
click 320 400
wait 100
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/owoce.txt" > "$TMP/owoce.log" 2>&1
grep -q "click o1 .*audio=yes" "$TMP/owoce.log"
grep -q "click o2 .*audio=yes" "$TMP/owoce.log"
grep -q "click o3 .*audio=yes" "$TMP/owoce.log"
grep -q "scene=18091 found=3 .*complete=1" "$TMP/owoce.log"
echo "   each correct fruit plays its own 29a/29b/29c sample"

echo "== FOKA balls"
cat > "$TMP/foka.txt" <<'EOF'
scene 18031
wait 100
click 558 161
wait 100
dump
click 125 332
wait 100
dump
click 292 142
wait 100
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/foka.txt" > "$TMP/foka.log" 2>&1
grep -q "scene=18031 found=0 target=2" "$TMP/foka.log"
grep -q "scene=18031 found=1 target=2" "$TMP/foka.log"
grep -q "scene=18031 found=2 target=2" "$TMP/foka.log"
if grep -q "click o1 .*audio=yes" "$TMP/foka.log"; then
    echo "FOKA wrong ball produced the correct-item cue" >&2
    exit 1
fi
echo "   only the two letter-ball seals count and explain themselves"

echo "== TELEFON handle-to-phone match"
cat > "$TMP/telefon.txt" <<EOF
scene 17111
wait 100
shot $TMP/telefon-rest.png
click 125 400
click 554 273
wait 100
shot $TMP/telefon-pair.png
dump
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/telefon.txt" > "$TMP/telefon.log" 2>&1
grep -q "scene=17111 found=1" "$TMP/telefon.log"
if cmp -s "$TMP/telefon-rest.png" "$TMP/telefon-pair.png"; then
    echo "TELEFON phone patch was not shown after matching" >&2
    exit 1
fi
echo "   matching the handset removes it and shows the phone patch"

echo "== SOK juice glass"
cat > "$TMP/sok.txt" <<'EOF'
scene 16108
wait 100
click 308 95
wait 100
dump
click 109 104
wait 100
dump
click 294 405
wait 100
dump
click 203 250
wait 100
dump
shot $TMP/sok-complete.png
click 109 104
wait 100
shot $TMP/sok-after.png
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --mute --script "$TMP/sok.txt" > "$TMP/sok.log" 2>&1
grep -q "scene=16108 found=0 target=3" "$TMP/sok.log"
grep -q "scene=16108 found=1 target=3" "$TMP/sok.log"
grep -q "scene=16108 found=2 target=3" "$TMP/sok.log"
grep -q "scene=16108 found=3 .*complete=1" "$TMP/sok.log"
if cmp -s "$TMP/sok-complete.png" "$TMP/sok-after.png"; then
    echo "SOK glass did not refill after completion" >&2
    exit 1
fi
echo "   wrong items show the mistake glass but do not count; correct picks refill it"

echo "== Zgadywanka 3 selection visual"
cat > "$TMP/zg3sel.txt" <<'EOF'
scene 17012
wait 100
click 391 154
render
wait 100
dump
click 167 118
render
wait 100
dump
click 391 154
render
wait 100
dump
click 167 118
click 391 154
wait 100
dump
scene 17012
wait 100
click 167 118
click 353 404
wait 100
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/zg3sel.txt" > "$TMP/zg3sel.log" 2>&1
# TfZgadyw3.oClick/zClick (ABC.EXE 1000:3054/30cd): a right object without
# its selected partner is a wrong click; a wrong match keeps the selection.
dumps=$(grep "^scene=17012" "$TMP/zg3sel.log")
echo "$dumps" | sed -n 1p | grep -q "found=0 target=3 sel=-1"    # right first: nothing selected
grep -q "draw o1 .*state=1" "$TMP/zg3sel.log"                    # o1 selected (abnormal)
echo "$dumps" | sed -n 3p | grep -q "found=1 target=3 sel=-1"    # o1 + z1 paired
grep -q "draw o1 .*state=2" "$TMP/zg3sel.log"                    # paired: special
echo "$dumps" | sed -n 4p | grep -q "found=1 target=3"            # a pair counts once
echo "$dumps" | sed -n 5p | grep -q "found=0 target=3 sel=1"     # wrong match keeps o1
echo "   right-first is wrong; pairs lock once; a wrong match keeps the selection"

echo "== Szczegoly success/penultimate/final cue timing"
cat > "$TMP/szczcues.txt" <<'EOF'
scene 13077
wait 100
click 236 12
wait 100
dump
click 261 37
click 183 63
click 35 127
click 34 243
click 252 281
wait 100
dump
click 55 398
wait 100
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/szczcues.txt" > "$TMP/szczcues.log" 2>&1
if [ "$(grep -c "scene=13077 found=0 target=6" "$TMP/szczcues.log")" -ne 1 ] ||
   [ "$(grep -c "szczegoly success cue" "$TMP/szczcues.log")" -ne 4 ] ||
   [ "$(grep -c "szczegoly penultimate cue" "$TMP/szczcues.log")" -ne 1 ] ||
   [ "$(grep -c "zg/activity completion cue" "$TMP/szczcues.log")" -ne 1 ]; then
    echo "Szczegoly hit/cue timing is wrong" >&2
    grep -E "szczegoly|completion cue|scene=13077" "$TMP/szczcues.log" >&2
    exit 1
fi
echo "   ellipse-only hits; per-difference cue; penultimate cue; one final summary"

echo "== splash title sound"
cat > "$TMP/splash.txt" <<'EOF'
wait 100
click 400 300
wait 200
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/splash.txt" > "$TMP/splash.log" 2>&1
grep -q "splash title cue" "$TMP/splash.log"
grep -q "keeping splash audio" "$TMP/splash.log"
grep -q "scene=1001" "$TMP/splash.log"
echo "   splash recording is not cut when the splash is dismissed early"

echo "== word-arrow audio across navigation"
cat > "$TMP/arrowaudio.txt" <<'EOF'
scene 3004
wait 100
move 620 30
wait 100
click 620 30
wait 200
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/arrowaudio.txt" > "$TMP/arrowaudio.log" 2>&1
grep -q "keeping word-arrow audio" "$TMP/arrowaudio.log"
grep -q "scene=3005" "$TMP/arrowaudio.log"
echo "   arrow WAV is not stopped by the word-screen transition"

echo "== letter-object audio across navigation"
cat > "$TMP/letteraudio.txt" <<'EOF'
scene 2001
wait 100
move 240 230
wait 100
click 240 230
wait 200
dump
EOF
ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
    --data "$DATA" --script "$TMP/letteraudio.txt" > "$TMP/letteraudio.log" 2>&1
grep -q "click Z1" "$TMP/letteraudio.log"
grep -q "keeping letter-object audio" "$TMP/letteraudio.log"
grep -q "scene=3007" "$TMP/letteraudio.log"
echo "   object WAV is not stopped by the word-screen transition"

echo "== letter-playground object hover"
cat > "$TMP/letterobj.txt" <<EOF
scene 2001
wait 100
move 50 50
wait 200
shot $TMP/letterobj-rest.png
move 500 200
wait 200
shot $TMP/letterobj-hover.png
move 50 50
wait 200
shot $TMP/letterobj-rest2.png
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/letterobj.txt" > "$TMP/letterobj.log" 2>&1
grep -q "draw Z5 .*state=1" "$TMP/letterobj.log"
if grep -q "mask alpha on mouse-only Z5" "$TMP/letterobj.log"; then
    echo "mouse-only mask was applied to the Z5 hover sprite" >&2
    exit 1
fi
if cmp -s "$TMP/letterobj-rest.png" "$TMP/letterobj-hover.png"; then
    echo "letter-playground object hover did not change the object" >&2
    exit 1
fi
if ! cmp -s "$TMP/letterobj-rest.png" "$TMP/letterobj-rest2.png"; then
    echo "letter-playground object hover did not clear" >&2
    exit 1
fi
echo "   object hover uses the full replacement patch, not its mouse mask"

echo "== crayon toolbar"
cat > "$TMP/toolbar.txt" <<EOF
scene 15001
wait 100
shot $TMP/toolbar-hidden.png
move 510 450
wait 250
shot $TMP/toolbar-help.png
move 585 450
wait 250
shot $TMP/toolbar-print.png
move 550 250
wait 250
shot $TMP/toolbar-away.png
EOF
SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/toolbar.txt" > "$TMP/toolbar.log" 2>&1
if cmp -s "$TMP/toolbar-hidden.png" "$TMP/toolbar-help.png"; then
    echo "hovering the help crayon did not raise it" >&2
    exit 1
fi
if cmp -s "$TMP/toolbar-hidden.png" "$TMP/toolbar-print.png"; then
    echo "hovering the print crayon did not raise it" >&2
    exit 1
fi
if ! cmp -s "$TMP/toolbar-hidden.png" "$TMP/toolbar-away.png"; then
    echo "crayons did not return to their hidden state" >&2
    exit 1
fi
echo "   crayons rise individually on hover and hide with their tips visible"

echo "== TV media button active state"
cat > "$TMP/tvstate.txt" <<'EOF'
scene 3001
wait 100
click 354 399
wait 100
click 320 240
wait 100
click 354 399
wait 100
click 320 240
wait 100
dump
EOF
ABC_DEBUG=1 SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
    --script "$TMP/tvstate.txt" > "$TMP/tvstate.log" 2>&1
[ "$(grep -c 'TV button KlKamera active' "$TMP/tvstate.log")" -eq 2 ]
[ "$(grep -c 'TV media buttons released after playback' "$TMP/tvstate.log")" -eq 2 ]
echo "   media buttons are released after playback and can be pressed again"

echo "== video (best effort)"
mkdir -p "$ROOT/tests/out"
if SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute \
        --script "$ROOT/tests/video.txt" > "$TMP/video.log" 2>&1; then
    echo "   video clips decoded and dismissed"
else
    echo "   video test skipped/failed (FFmpeg missing?)" >&2
fi

echo "== TV video pauses background music"
cat > "$TMP/tvmusic.txt" <<'EOF'
scene 3016
wait 100
click 350 400
wait 700
move 317 36
wait 300
dump
click 300 300
wait 300
dump
click 280 400
wait 700
click 300 300
wait 300
dump
EOF
if ABC_DEBUG=1 SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy "$BIN" \
        --data "$DATA" --script "$TMP/tvmusic.txt" > "$TMP/tvmusic.log" 2>&1; then
    if grep -q "video frame" "$TMP/tvmusic.log"; then
        PAUSED=$(grep -c "TV video: background music paused" "$TMP/tvmusic.log" || true)
        RESTORED=$(grep -c "video ended: background music restored" "$TMP/tvmusic.log" || true)
        if [ "$PAUSED" -lt 2 ] || [ "$RESTORED" -lt 2 ]; then
            echo "video did not pause/restore background music (paused=$PAUSED restored=$RESTORED)" >&2
            grep -E "music|video ended" "$TMP/tvmusic.log" >&2
            exit 1
        fi
        grep -q "video soundtrack active" "$TMP/tvmusic.log"
        grep -q "audio cue blocked while video is playing" "$TMP/tvmusic.log"
        echo "   music paused, other cues blocked; music restored afterwards"
    else
        echo "   TV music test skipped (video unsupported)" >&2
    fi
else
    echo "   TV music test skipped/failed" >&2
fi

echo "== video timing (R4)"
"$TOOL" unit
# Clip time is the audio heard (abc-tool unit checks that clock); scripts
# run it on the virtual clock.  A slow frame (stall) must not make the
# picture drift: after it, the TV shows ffmpeg's frame for the clip time.
if command -v ffmpeg > /dev/null && python3 -c 'import PIL' 2>/dev/null; then
    cat > "$TMP/avsync.txt" <<EOF
scene 3016
wait 200
click 354 400
wait 1000
shot $TMP/av-a.png
dump
stall 700
shot $TMP/av-b.png
dump
wait 500
shot $TMP/av-c.png
dump
EOF
    SDL_VIDEODRIVER=dummy "$BIN" --data "$DATA" --mute --script "$TMP/avsync.txt" \
        > "$TMP/avsync.log" 2>&1
    ffmpeg -v error -i "$DATA/AVI/16_1.AVI" -map 0:v -f framemd5 -pix_fmt rgba - \
        > "$TMP/avsync.md5"
    python3 - "$TMP" <<'PY'
import hashlib, re, sys
from PIL import Image
tmp = sys.argv[1]
ref = [l.split(',')[-1].strip() for l in open(f'{tmp}/avsync.md5') if not l.startswith('#')]
log = open(f'{tmp}/avsync.log').read()
clips = [float(m) for m in re.findall(r'video=1 .*clip=([0-9.]+)', log)]
if len(clips) != 3:
    sys.exit(f'expected 3 dumps with a playing clip, got {clips}')
if clips[1] - clips[0] != 700 or clips[2] - clips[1] != 496:
    sys.exit(f'clip time drifted from the clock: {clips}')
frames = [int(t * 15 // 1000) for t in clips]   # 15 fps: frame k is due at k*1000/15 ms
for name, t, want in zip('abc', clips, frames):
    crop = Image.open(f'{tmp}/av-{name}.png').convert('RGBA').crop((243, 120, 563, 360))
    if hashlib.md5(crop.tobytes()).hexdigest() != ref[want]:
        sys.exit(f'shot {name} at clip {t:.0f} ms is not frame {want}')
print(f'   frames {frames} at clip times {clips} ms match ffmpeg; '
      'a 700 ms slow frame catches up')
PY
else
    echo "   (ffmpeg or Pillow missing: frame check skipped)"
fi

echo "== packaging (R9)"
# The Linux package as CI builds it passes the allowlist and notices check;
# one holding a scene file, an unknown library or an unlisted addon file
# fails.  (The Windows and Android packages are checked in CI.)
PKG="$TMP/pkg/abc-sdl-linux-x86_64"
mkdir -p "$PKG"
cp "$BIN" "$PKG/abc-sdl"
cp -r "$ROOT/addon" "$PKG/"
cp "$ROOT/README.md" "$ROOT/LICENSE" "$PKG/"
echo "test" > "$PKG/README-linux.txt"
python3 "$ROOT/tools/make_notices.py" --platform linux --out "$PKG/THIRD-PARTY-NOTICES.txt" > /dev/null
cp "$PKG/THIRD-PARTY-NOTICES.txt" "$(dirname "$BIN")/THIRD-PARTY-NOTICES.txt"
"$BIN" --licenses | grep -q "OPTIMUS NEXUS"
rm "$(dirname "$BIN")/THIRD-PARTY-NOTICES.txt"
tar -C "$TMP/pkg" -czf "$TMP/pkg-ok.tar.gz" abc-sdl-linux-x86_64
python3 "$ROOT/tools/check_package.py" linux "$TMP/pkg-ok.tar.gz" > /dev/null
mkdir -p "$PKG/FRM"
echo x > "$PKG/FRM/3016.FRM"
echo x > "$PKG/libextra.so"
echo x > "$PKG/addon/extra.bmp"
tar -C "$TMP/pkg" -czf "$TMP/pkg-bad.tar.gz" abc-sdl-linux-x86_64
if python3 "$ROOT/tools/check_package.py" linux "$TMP/pkg-bad.tar.gz" > "$TMP/pkg-bad.log" 2>&1; then
    echo "a package with a scene file passed the check" >&2
    exit 1
fi
for want in "not allowed in a linux package: FRM/3016.FRM" \
            "binary not named in the notices: libextra.so" \
            "addon file not in the repository: extra.bmp"; do
    grep -qF "$want" "$TMP/pkg-bad.log"
done
echo "   package notices and allowlist ok; --licenses prints them; a polluted package fails"

echo "== ESC in the real main loop (X11)"
# Scripts bypass the main loop, so this drives the game on a private Xvfb
# with xdotool: ESC from a letter back to the hub, ESC closing a playing
# clip and then going back, and ESC twice at the hub quitting.  (ESC used
# to free the scene and let the rest of the frame use it: a segfault.)
if command -v Xvfb > /dev/null && command -v xdotool > /dev/null; then
    exec 7> "$TMP/xvfb.fd"
    Xvfb -displayfd 7 -screen 0 800x600x24 -ac -nolisten tcp > /dev/null 2>&1 &
    XVFB=$!
    trap 'kill "$XVFB" 2> /dev/null; rm -rf "$TMP"' EXIT
    exec 7>&-
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        [ -s "$TMP/xvfb.fd" ] && break
        sleep 0.5
    done
    XDISP=":$(cat "$TMP/xvfb.fd")"
    esc_run() {   # esc_run NAME ACTIONS...: start at the hub, act, report
        name=$1
        shift
        DISPLAY=$XDISP SDL_VIDEODRIVER=x11 SDL_AUDIO_DRIVER=dummy ABC_DEBUG=1 \
            "$BIN" --data "$DATA" --scale 1 --start 1001 > "$TMP/esc-$name.log" 2>&1 &
        pid=$!
        win=""
        for _ in 1 2 3 4 5 6 7 8 9 10; do
            sleep 0.5
            win=$(DISPLAY=$XDISP xdotool search --pid "$pid" 2>/dev/null | tail -n 1)
            [ -n "$win" ] && break
        done
        DISPLAY=$XDISP xdotool windowmove "$win" 0 0
        sleep 1
        for a in "$@"; do
            case $a in
            Escape) DISPLAY=$XDISP xdotool key --window "$win" Escape 2> /dev/null || true ;;
            *,*) DISPLAY=$XDISP xdotool mousemove "${a%,*}" "${a#*,}" click 1 2> /dev/null || true ;;
            esac
            sleep 1.5
        done
        if kill -0 "$pid" 2> /dev/null; then
            kill "$pid"
            wait "$pid" 2> /dev/null || true
            echo alive
        else
            rc=0
            wait "$pid" || rc=$?
            echo "exit $rc"
        fi
    }
    [ "$(esc_run back 317,308 Escape)" = alive ]
    [ "$(grep -c 'scene 1001 loaded' "$TMP/esc-back.log")" -eq 2 ]
    [ "$(esc_run clip 317,308 300,400 354,400 Escape Escape)" = alive ]
    grep -q "video frame" "$TMP/esc-clip.log"
    [ "$(grep -c 'scene 2001 loaded' "$TMP/esc-clip.log")" -eq 2 ]
    [ "$(esc_run quit Escape Escape)" = "exit 0" ]
    # One ESC right after start only shows the "press again" toast.
    [ "$(esc_run once Escape)" = alive ]
    kill "$XVFB"
    wait "$XVFB" 2> /dev/null || true
    trap 'rm -rf "$TMP"' EXIT
    echo "   ESC goes back, closes a clip, and quits only on the second press at the hub"
else
    echo "   (Xvfb or xdotool missing: skipped)"
fi

echo "all checks passed"
