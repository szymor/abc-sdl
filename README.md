# Moje Pierwsze ABC — SDL3 re-implementation

[![Build](https://github.com/szymor/abc-sdl/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/szymor/abc-sdl/actions/workflows/build.yml)

A from-scratch C11/SDL3 port of the 1996 Polish children's CD-ROM
**Moje Pierwsze ABC** (“My First ABC”, OPTIMUS NEXUS / “WiT & Luk”).

The original is a 16-bit Windows 3.1 / Delphi 1 application running at
640×480 in 256 colours. This port is **data-driven**: it reads the original
`FRM` scene files, embedded bitmaps and WAVs, and the `WAV/`, `MIDI/` and
`AVI/` directories directly, and interprets the same component model at
runtime. There is no per-scene code.

The reverse-engineering specification this port is based on lives in
[`abc-re/docs`](docs/abc-re/docs).

---

## Status

| area | state |
|------|-------|
| DFM/FRM parser | complete — all **294 scenes / 6330 component streams** parse with 0 errors |
| Scene manager | complete — ID-driven navigation, 640×480 logical canvas, letterboxed scaling |
| Splash (Winietka) | complete — 4 s timer, click to skip, plays `WAV/00.WAV` |
| Train hub (Ciuchcia) | complete — 24 calibrated wagon hitboxes, edge scrolling, persistent scroll position, mouse wheel, exit, credits video |
| Letter playground (Literka) | complete — hover-reveal objects, all 24 letters; touch reveals with a first tap (`src/touch.c`) |
| Word screen (Telewizorek) | complete — titles, sprites, word arrows, letter buttons, train icon, MIDI |
| Colouring book (Kolorowanka) | complete — 14-colour palette with normal/selected swatch shapes, centre sampling, line-mask flood fill, reset, PNG export |
| Puzzle (Puzzle) | complete — drag or click-to-place, index pairing, completion |
| Assemble (Skladanka) | complete — one-click part placement into `_MapHS` slots, map-relative images, alternative designs, completion |
| Spot the difference (Szczegoly) | complete — paired differences, highlights, completion |
| Maze (Labirynt) | complete — 1-bpp collision map, cursor-following player, good/bad exits |
| Zgadywanka 1–4 | complete — all 35 scenes, counters and feedback |
| Audio | WAV one-shots + spoken task cues (SDL3_mixer), looping shuffled MIDI playlists (the disc `.MID` files on an emulated OPL3 FM chip, every platform); one spoken cue at a time, while short SFX such as the wrong-answer buzz may mix over speech |
| Video (AVI) | complete — Cinepak/MSVideo1/Indeo3 decoded by FFmpeg into the `TEkran` rect, with audio |
| Cursors (`PEDZEL`, `LIT_*`) | read from the user's `ABC.EXE` at run time, coloured by the Windows AND/XOR rule and drawn into the picture (they scale with it); the maze letter is the scene's `LIT_*` cursor |
| Printing | exports a PNG instead of GDI printing |
| Android | Gradle/NDK port with first-run CD-data import, touch controls, decode-only FFmpeg and the same OPL3 FM music |

Every scene was loaded and drawn in a headless pass (`--script` over all 294
IDs) without errors. Every game module was driven to completion by scripted
clicks and returned to the expected word scene.

---

## Build

Requirements:

* C17 and C++17 compilers (C++ only for the bundled ymfm OPL3 emulator), CMake ≥ 3.20
* SDL3, SDL3_image, SDL3_mixer
* FFmpeg development libraries (libavformat/avcodec/swscale/swresample) for AVI
* Nothing extra for music: the OPL3 emulator (ymfm) and the FM instrument bank
  (Freedoom GENMIDI) are bundled, see [`third_party/LICENSES.md`](third_party/LICENSES.md)

On Arch:

```bash
sudo pacman -S base-devel cmake sdl3 sdl3_image sdl3_mixer ffmpeg
```

Build:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Run

```bash
./build/abc-sdl
```

On first run the game opens the system file picker: choose the disc image
(`.iso`, or a raw `.mdf`/`.bin` such as Alcohol 120%'s), or `ABC.EXE` inside a
folder with the disc's files (`FRM/`, `WAV/`, `MIDI/`, `AVI/` next to it). The
image is read in place, nothing is extracted. The choice is remembered in `settings.ini` under SDL's per-user
data folder (`~/.local/share/abc-sdl/abc-sdl/` on Linux,
`%APPDATA%\abc-sdl\abc-sdl\` on Windows); `--choose-data` asks again.

`--data PATH` (an image or a folder) or `$ABC_DATA` overrides the remembered
choice for one run. Development builds (not Release) also still try the
original's `ABC.INI` (`Glowny=`), `./abc` and `docs/abc-re/abc`.

Assets missing from the disc tree are looked up in an addon directory. The
default is `./addon` in the repository root (also found as `../addon` when
running from `build/`); `--addon DIR` overrides it. The disc
tree always wins when it contains the file. The addon may hold only
project-made files, each with author and licence; today that is one CC BY photo
for IGLO (see [`addon/README.md`](addon/README.md)).

Default start scene is `100` (splash). Options (`abc-sdl --help`):

```
Playing:
--data PATH       the disc image or folder (see above)
--choose-data     open the file picker again and remember the new choice
--fullscreen      start fullscreen (F11 or Alt+Enter toggles; F10 cycles
                  scaling: fit, integer, smooth, remembered)
--scale N         initial window size, N x 640x480 (default 2)
--mute            no sound

Development:
--start ID        open a specific scene (e.g. 1001 train, 3016 CYMBALKI)
--addon DIR       project-made extra assets (default: ./addon, then ../addon)
--view [NAME]     viewer: browse every bitmap of a scene ("3046"), jump to a
                  component ("3046/rzecz") or play a clip ("AVI/9_2.AVI");
                  arrows step bitmaps and scenes, Space animates frames
--shot ID         render one scene as the game draws it to a PNG and exit
--out FILE        output PNG for --shot, or for --view (one view, then exit)
--script FILE     run a script: scene, render, move, click, down, up, wait,
                  shot, dump, player (see Testing)
```

Numbers are checked (`--start abc` is an error, not scene 0). Format checks
and dumps live in `abc-tool` (`self-test`, `dump-scene`, `dump-bmp`,
`dump-wav`, `dump-cursor`, `dump-midi`, `render-midi`); `ABC_DEBUG=1` makes
the game log its decisions.

### Android

The Android app contains **no original game data**.  On first launch it asks
for the extracted `abc/` folder, copies it into app-private storage, and then
runs the same native engine.  The `addon/` tree (project-made files only) is
embedded in the APK and installed automatically; there is no separate add-on
folder picker.

```bash
tools/fetch_android_deps.sh
NDK=$ANDROID_HOME/ndk/28.2.13676358 tools/ndk-build-ffmpeg.sh
cd android && ./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

See [`docs/ANDROID.md`](docs/ANDROID.md) for the content importer, developer
shortcut (`adb push`), debug start scenes, touch controls and licensing notes.

### CI builds

Every push to `master` (or a manual workflow run) builds:

* Linux x86_64 (`Arch` container) — `abc-sdl-linux-x86_64.tar.gz`
* Windows x86_64 (MSYS2/MinGW) — `abc-sdl-windows-x86_64.zip`
* Android release APK (arm64-v8a + x86_64) — `abc-sdl-android-release.apk`

The artifacts are attached to the GitHub Actions run. A successful run also
replaces the rolling release tagged
[`latest`](https://github.com/szymor/abc-sdl/releases/tag/latest), so its three
assets always point at the newest successful `master` build.

### Controls

| input | action |
|-------|--------|
| mouse / click | interact |
| hover | reveals objects in the letter playground; raises individual crayons in the game toolbar at the bottom-right |
| wheel / ← → (train) | scroll the train |
| ESC | close overlay, go back one scene, or quit |
| F11 / Alt+Enter | fullscreen |
| F12 | save a screenshot to `screenshots/` |

The train strip keeps its horizontal position for the whole session: leaving
the hub for a letter/game and returning restores the same scroll offset.

### Audio

WAV playback uses SDL3_mixer. Music is the disc's own `.MID` files, played on
an emulated Yamaha YMF262 (OPL3) FM chip, the sound most Sound Blaster owners
heard in 1996 (owner decision, `docs/PLAN.md`). `src/midi.c` reads the files,
`src/fmsynth.c` plays General MIDI on the chip with the Freedoom GENMIDI
instrument bank, and `src/opl.cpp` wraps the bundled ymfm emulator. The synth
renders into its own SDL audio stream at the chip's 49716 Hz; SDL resamples it.
Each track is played once and then followed by a randomly chosen track from
the same playlist, so the music loops without repeating a fixed order (the
original `TRandomMediaPlayer` rule is still to be traced, REPAIR_PLAN R3).

`abc-tool render-midi FILE.MID OUT.wav` renders a song offline;
`abc-tool dump-midi FILE.MID` prints its merged event list, which
`tools/midi_dump.py --compare build/abc-tool DATA/MIDI` checks against the
independent `mido` library.

---

## Project layout

```
src/main.c      args, scene manager loop, window/canvas scaling, script runner
src/dfm.c       Delphi binary DFM (TPF0) parser (strict; fails with the byte offset)
src/bmp.c       DIB decoder for the embedded bitmaps (checked against Pillow)
src/wav.c       RIFF WAVE header check for the disc's sounds
src/tool/       abc-tool: headless dumps and self-test of all disc formats
src/scene.c     FRM loader → components, bitmaps/masks, rendering, hit testing,
                generic component state machine, transitions
src/modules.c   per-module behaviour for all 10 module families
src/audio.c     WAV cache/one-shots, MIDI playlists
src/midi.c      Standard MIDI File reader (tracks merged, tempo map applied)
src/fmsynth.c   General MIDI on OPL3: GENMIDI patches, voices, song player
src/opl.cpp     C wrapper around the bundled ymfm YMF262 emulator
third_party/    ymfm (BSD-3) and the licence notices of bundled code
src/video.c     AVI demux/decode (FFmpeg), frame timing, audio extraction
src/font.c      tiny 5×7 bitmap font for placeholders and toasts
src/util.c      file loading, case-insensitive Windows path resolution
src/ne.c        Win16 NE resource reader (cursors from the user's ABC.EXE)
src/platform/   Android/desktop paths, content roots, audio-focus bridge
android/        Gradle project, content importer, Java activity/bridge
tools/          Android deps/FFmpeg builds, launcher icon, format cross-checks
                (check_formats.py, midi_dump.py), bank and photo generators
```

The format readers (util, dfm, ne, bmp, wav, midi) build as the headless
`abc_core` library, shared by the player and `abc-tool`.

The engine mirrors the original's component semantics:

* `_BMPNumerNormal/Abnormal/Special` frame selectors (`-2` hidden, `0` = first
  frame, 1-based otherwise).
* `_AutoClickChange`, `_AutoMoveChange`, `_AutoClickExit`, `_ModalResult`.
* `_WaveClickFile`, `_WaveClickFile2`, `_WaveAutoPlay`, embedded
  `_WaveNormal/_WaveAbnormal/Wave.Data`.
* `TWysunBMP` slide-in toolbar, `TAnimujBMP` frame sequences,
  `TPrzesunBMP` computed strip, `TLabirynt`, `TSprawdzanie`,
  `TMapowanie`/`TMapowHotSpot`, `TEkran`, `TRandomMediaPlayer`.

Navigation is exactly the original model: a clicked component returns
`_ModalResult` (the next scene ID), `9999` exits.

### Bitmaps and masks

BMPs are decoded with SDL and uploaded as nearest-neighbour textures. 1-bpp
`_BMPMap*` blobs are parsed directly from their BMP payload so that palette
quirks cannot flip the meaning of the mask:

* the train's wagon hitboxes are derived from the 4050×145 mask (25 content
  runs: locomotive + A…Z);
* the maze's collision map is indexed top-down, matching its `wejscieX/Y`
  entrance coordinates; white is walkable floor and black is wall;
* sprite masks are used for mouse hit testing when they form a silhouette;
* Skladanka placed parts use their mask as an alpha silhouette; the mask
  palette is inspected because most use white=0/black=1 but some (AUTO `m4`)
  store the black silhouette in palette slot 0.

---

## Content fidelity

The port follows the original disc's data, with the explicitly requested
navigation/media fixes listed below:

* word 113 does not exist;
* YETI is still word 135, after the Z words;
* unused letter hotspots in the other letters keep their fallback links to
  words 1/5.

Requested fixes that are active by default. Each is a switchable port fix
(`abc-sdl --list-fixes` shows them with the evidence for the original
behaviour); `--original` turns them all off, `fix.NAME=0` in `settings.ini`
turns off a single one:

* **IGLO navigation:** the I word arrows are re-linked through IGLO (3046), so
  it is reachable by default; the arrow click sounds are re-pointed to IGLO's
  own samples (`46cm`/`46ck`), not the old IREK/IGŁA targets. The word screen
  and puzzle already exist; its photo (`46_2.AVI`) is missing from the disc
  and is built at run time (see "Absent/reused clips"). The I letter
  playground has a hotspot over the baked igloo. Hovering it shows the IGLO
  word-screen object's hover picture (`FRM/3046.FRM`, component `rzecz`),
  scaled into the igloo's place in the scene's palette, with the needle of
  the IGŁA word screen (`FRM/3047.FRM`) drawn over the scene's own needle,
  and plays that object's 0.3 s cue; clicking it opens IGLO.
  The picture is rebuilt from the user's disc by `build_iglo_hover` in
  `src/scene.c`.
* **Word-entry audio:** clicking a word-screen arrow or a letter-playground
  object plays the target word's click WAV. That WAV is no longer stopped by
  the immediately following scene change, so the recording is actually audible
  before the next word appears.
* **Word title/object voice alternation:** successive clicks on the title or
  object image alternate between the K and M recordings (`Nsk`/`Nsm` and
  `Nck`/`Ncm`). The first click keeps the original state-appropriate take;
  later clicks switch variants. Two scenes that reference only one take
  (`3030`, `3070`) use the sibling K/M WAV file.
* **SOK juice glass:** exactly three of the six visible items are correct.
  Correct picks replace the glass with the matching juice; wrong picks show
  the upside-down empty glass but do not count toward completion. After
  completion, valid fruits remain clickable and still refill the glass.
* **OWOCE per-item audio:** each correct fruit uses its own click sample
  (`29a`–`29c`); the generic `waveOK` is used only for Zg4 items without a
  per-item voice.
* **FOKA balls:** only the two seals with letter-bearing balls (`o4`, `o5`)
  count. Wrong balls show the no-ball mistake patch, do not count, and do not
  play the correct-object explanation; the two correct seals use `s03dz` as
  the completion cue.
* **TELEFON matching:** matching a left handset to its right phone removes
  the handset patch and shows the phone patch; this is a static frame swap,
  not an animation. Object hitboxes are the component rectangles; TELEFON does
  not use bitmap mouse masks.
* **Zgadywanka 3 selection:** the left target must be chosen first; a
  right-side object clicked first is ignored. The left target uses its own
  red-outline abnormal frame for selection; there is no white selection
  rectangle. A correct pair switches that target to its paired-object special
  frame and locks both items against another match. A wrong second click
  clears the pending left selection.
* **Maze interaction:** the collision bitmap is indexed in visible top-down
  coordinates, with white as the walkable floor and black as walls, so the
  letter follows the pointer through the actual corridors. The right-hand goal
  pictures are destinations, not buttons; clicking them is consumed silently
  and can never win the maze.
* **Letter-playground object hover:** `_BMPMapMouse` masks are used for hit
  testing only, not as sprite alpha. Hovering the A playground pineapple now
  draws its complete replacement patch instead of compositing the new fruit
  over the baked one.
* **YETI navigation:** YETI is the only Y word, so its two arrow hotspots are
  inactive instead of inventing a destination (the shipped data points them
  back at 3135). The arrow artwork is baked into `tlo`; it is left visible,
  but the controls cannot be clicked. The six bogus fallback hotspots in the Y
  letter scene (2023) are hidden and inactive.
* **Absent/reused clips:** a film/photo button is enabled only if the clip
  belonging to that word (`<word>_1.AVI` / `<word>_2.AVI`) exists. This
  disables `4_1` and `135_1` and also stops words 6 and 135 from playing the
  unrelated `9_2.AVI` (the ladybird) through their photo buttons. The IGLO
  photo `46_2.AVI` is missing from the disc; a port addition builds it at run
  time from the CC BY photo in `addon/IGLO/` and the TV border common to the
  disc's photo stills (`src/recipes.c`), shown silently for 5 s. Disabled buttons use the
  flat yellow placeholder baked into `tlo`; no translucent hotspot tint is
  drawn over it.
* **Puzzle board:** the `p01…p14` slots are filled with their VCL `Color` and
  a black grid, matching the original red board instead of showing the word
  picture through the cells.
* **Transparency:** the train strip and the pencil toolbar use their 1-bpp
  silhouette masks as alpha (this preserves the crayons' graphite tips and
  black dots); shape masks (e.g. the pineapple in letter A) are applied the
  same way. Animation backdrops remove only border-connected black, so
  interior black artwork is kept. Magenta is keyed only when it forms the
  border-connected backdrop, so opaque magenta artwork such as PIES' rabbit
  body stays solid.
* **Crayon toolbar:** `kHelp`, `kReset`, `kPrint` and `kBack` animate
  independently, not as a batch. Each starts hidden with its triangular tip
  visible (`_DoKiedyWsowac` pixels), rises when hovered, and slides back down
  when the pointer leaves.
* **Task instructions:** entering a game scene plays the same spoken cue as
  its HELP pencil (`WAV/01.WAV`, `02.WAV`, …), and HELP now reliably replays
  it instead of the generic sound.
* **Reset:** the `kReset` pencil resets the activity and then speaks the same
  rules cue as HELP. It no longer replays its own shorter hover phrase.
* **Puzzle feedback:** placing each piece plays a short placement click; the
  long spoken congratulation (`_WaveLicznik`, `02a.wav`) plays only once,
  when the last piece is in place. A piece dropped on the wrong slot returns
  to its normal tray frame and stays retryable; clicking it again selects it
  and restores normal interaction (no permanent gray state).
* **Layout and word-screen overlays:** `Align=alClient` backgrounds use their
  native 640×480 bitmap; several scenes keep a stale 648×488 design size in the
  DFM, but the artwork is 640×480. Word and letter forms are positioned at
  origin `(0,0)`. `tlo` already contains the whole word, both `Aa` forms, the
  object, arrows, media buttons and train icon. The arrows are invisible click
  targets; the syllable strip, letter highlights, object highlight and the
  larger train icon are hover-only overlays. TV media buttons have no hover
  change, but a click switches that button to its pressed/active frame; the
  four buttons are mutually exclusive. Unlike the original (which kept the
  last button pressed), the button is released when the clip ends or is
  dismissed, so it visibly offers itself for another playback. The title is
  whole at rest and separates
  into syllables (`CYM BAL KI`) only while hovered. The syllable strip is a
  separate pre-rendered bitmap blitted at native size, not runtime text; its
  lettering is slightly lighter than the baked title, as on the disc.
* **Puzzle borders and alignment:** the piece sheets use their per-scene
  corner colour as the VCL transparent colour, so the pink/purple/green
  borders no longer show between placed pieces. The placed frame's transparent
  border is compensated by its measured content offset, and the piece is
  clipped to its slot, so picture chunks line up instead of shifting by
  2–4 px. Anti-aliased edge pixels are excluded from the content rectangle,
  and only border-connected tray-colour pixels are keyed, so a one-pixel
  fringe cannot leave the background colour inside the assembled picture.
  Selecting a piece switches its tinted tray frame to the original-colour
  frame; no selection rectangle is drawn. Wrong assignments clear the
  selection and restore the tray frame. While dragged, the piece is rendered
  above the assembled picture. Its measured content rectangle stays opaque;
  only pixels outside it are made transparent,
  so picture areas matching the tray colour never become holes. The same
  measurement excludes one-pixel tray-colour border columns that would
  otherwise show as vertical bars in the assembled picture.
* **Colouring palette and fill:** the rounded swatches are baked into `tlo`;
  the selected colour is the separate bow-tie-shaped sprite and is the only
  palette sprite shown (initial selection: green). Swatch colours come from
  the centre of the palette chip, and the flood fill uses the original black
  line art as its barrier. Anti-aliased grey edge pixels are recoloured as
  well, so fills meet the ink instead of leaving a light rim.
* **One voice at a time:** spoken cues are exclusive — starting a new speech
  cue stops the previous speech cue. Choosing an item therefore cuts the
  rules explanation. Non-speech effects are allowed to mix over speech: the
  wrong-answer buzz is an SFX track, so a wrongly chosen item's spoken
  explanation continues under the buzz. Pencil hover hints still play, but
  only after the pointer has dwelt on the pencil for 250 ms. MIDI music runs
  independently of speech and SFX.
* **Video/audio:** video frames are scheduled by PTS so long clips stay in
  sync with their audio; leaving a scene or closing a video stops its sound.
  TV and credits videos pause the background MIDI playlist (including any
  buffered synth notes) and resume it at the same tick when playback ends or
  the clip is dismissed. While a video is active its soundtrack is exclusive:
  speech and SFX requests are ignored, and generic stop-all operations cannot
  stop the video track.
* **Activity completion:** a solved game now stays on its completed screen;
  the child leaves with the blue `kBack` pencil (or the train icon where
  present). There is no automatic return to the word scene.
* **Correct/wrong-answer feedback:** Zgadywanka 1 plays the selected
  hotspot's spoken cue (`WAV/1d.WAV` for the correct record, `1a/1b/1c` for
  the distractors) instead of the empty `waveK` player. The wrong-answer buzz
  is mixed over the distractor's explanation, so the child hears both “what
  this is” and the wrong feedback.
* **Szczegoly highlights and cues:** found differences are marked with red
  ellipse outlines (the `x/y` hotspots are ellipse bounds, not rectangles);
  clicks outside the ellipse are ignored and silent. Each difference plays
  the short `wave` success cue. When only one difference remains, the
  `_WaveLicznikAlarm` cue (MOST: `04a.WAV`) plays; the `_WaveLicznik` summary
  (`04b.WAV`) plays only after the last difference.
* **Zgadywanka cue timing:** Zgadywanka 2 plays the selected object’s spoken
  cue on each correct pick; Zgadywanka 3/4 play the short `waveOK` cue on each
  non-final match. The longer `_WaveLicznik` recording is the completion
  message and now plays only when the whole task is finished.

Where the original data is ambiguous, the port uses the observable behaviour
and documents the inference:

* **Zgadywanka 1** — visible `o_i` is the correct object, visible `z_i` are
  distractors; correct plays `AnimOK`, wrong plays `AnimZle`.
* **Zgadywanka 2** — `o_i` are the correct object hotspots, `n_i` the wrong
  ones, `z_i` the result sprites revealed in the scene. When `_Licznik` is 0
  the visible `o` count is used so the two affected pages stay playable.
* **Zgadywanka 3** — `o_i` silhouettes and `z_i` objects pair by index.
* **Zgadywanka 4** — visible `o_i` are the targets; `_Licznik = 100` is kept
  as the original “no target” sentinel.
* **Skladanka** — clicking a tray part places it immediately in its `_MapHS`
  slot (the original has no second drop click); `TMapowanie` coordinates are
  relative to the `map` picture, and a part's `_BMPNumerSpecial` selects which
  target frame is shown. Alternative parts replace the same slot; clicking the
  same part again takes it out. Completion counts distinct filled slots, not
  pieces.
* **Puzzle** — pieces `kNN` and slots `pNN` pair by index; the tray state keeps
  the original magenta key rectangle, as the original does, and the board uses
  the per-cell VCL colours plus black grid lines.
* **Spot the difference** — found pairs are highlighted with the components'
  `Color` (red) outlines on both pictures.

---

## Testing

A headless regression suite lives in [`tests/run.sh`](tests/run.sh). It checks
the parser counts, loads and renders every scene, walks the train→letter→word
→game→word flow, completes every activity, verifies the YETI fix, absent-clip
handling and task-cue playback, checks IGLO navigation, and plays video clips:

```bash
DATA=docs/abc-re/abc tests/run.sh
```

With `IMAGE=/path/to/ABC.mdf` (or `.iso`) the suite also reads the CD image
and checks that it gives the same scenes, music and clips as the folder.

Scripts run on a virtual clock with a fixed random seed: `wait` moves the
game's time forward without sleeping, so a run repeats exactly (the suite
checks this) and takes as long as the work, not the waits. Unknown script
commands and bad arguments fail the run with the line number.

`tools/check` runs everything: the suite on a Release build, the suite again
on an ASan + UBSan build (plus a leak-checked `abc-tool self-test`), and with
`--fuzz SECONDS` the libFuzzer targets for the scene, bitmap, WAV, MIDI and
EXE-resource readers (clang; seeded from your disc into the git-ignored
`build-fuzz/`):

```bash
DATA=docs/abc-re/abc tools/check --fuzz 60
```

### Comparison with the original (R8)

`tools/regress.py` runs the original `ABC.EXE` under Wine on a private Xvfb
display and the port with `--original`, drives both through the screens in
[`tests/regress/screens.txt`](tests/regress/screens.txt) and compares the
pictures pixel by pixel. It needs Wine with Win16 support, Xvfb, xdotool,
ImageMagick and Pillow, and the extracted disc folder (not an image). It works
on a copy of `ABC.EXE` with the 256-colour check patched out (one byte), kept
with the Wine prefix and the report in `~/.cache/abc-sdl/regress/`. Captures
are pictures of the disc: never commit them.

```bash
tools/regress.py --data /path/to/disc
```

Screens marked `known` are differences still to be fixed; the run fails on
any other difference, or if a known one starts to match.

Individual tools:

Data validation (no window needed; the folder or the CD image):

```bash
./build/abc-tool self-test docs/abc-re/abc
# scenes 294, records 6330, bitmaps 3976, embedded WAVs 2261, loose WAVs 854, MIDI 16, cursors 3
# self-test: ok (0 failures)
```

Render a scene:

```bash
SDL_VIDEODRIVER=dummy ./build/abc-sdl --data docs/abc-re/abc --mute \
    --shot 3016 --out /tmp/3016.png
```

Scripted interaction (headless). Commands: `scene ID`, `move X Y`,
`click X Y`, `down/up X Y`, `wait MS`, `player X Y`, `render`, `dump`,
`shot FILE`.

```
scene 1001
wait 100
click 317 308        # wagon A
wait 200
move 280 360         # hover the record player
click 280 360        # open ADAPTER (3001)
click 500 398        # KlGra → Zgadywanka 1 (15001)
click 560 180        # correct answer
wait 9000
dump                 # back in 3001
```

```bash
SDL_VIDEODRIVER=dummy ./build/abc-sdl --data docs/abc-re/abc --mute \
    --script /tmp/flow.txt
```

Set `ABC_DEBUG=1` for component-draw, palette and train-box diagnostics.

---

## Video playback

AVI clips are demuxed and decoded with FFmpeg. Video frames are scaled into
the scene's `TEkran` rectangle (320×240 in the original layout); the credits
clip (`AUTORZY.AVI`) plays full-screen from the train hub's rabbit. The
stream's audio is decoded once to 44.1 kHz stereo PCM and played through the
same mixer as the WAV one-shots. Frame presentation is driven by the stream's
PTS (not a fixed frame counter), so long clips remain in sync; closing the
video or changing scenes stops its audio. TV and credits clips pause the
scene's MIDI playlist while they play and resume it afterwards. When FFmpeg is
unavailable at build time the old placeholder card is used instead.

## Cursors

The brush (`PEDZEL`) and the twelve maze letters (`LIT_C`, `LIT_D`, …) are
`RT_GROUP_CURSOR` resources in `ABC.EXE`. `src/ne.c` reads them from the
user's executable at run time; nothing extracted from the EXE is stored in
the repository. Cursor pixels follow the Windows rule (AND 0 + XOR 0 black, AND 0 + XOR 1
white, AND 1 transparent; no disc cursor uses the inverting combination), and
the port draws them into the 640×480 picture, so they scale with it; saved
pictures and screenshots leave them out. The brush shows while a colouring page
is open (it loads `PEDZEL`); other scenes use the system arrow, which stands in
for Windows' own arrow (not on the disc). In the maze, `TLoadCursors` loads the
word's letter cursor and `TLabirynt` names it as its object
(`_KursorObiekt = 1`): the letter the child steers is that cursor, drawn at the
object's position. How the original moves it is still to be traced (R3).

**Next milestones**

See [`docs/PLAN.md`](docs/PLAN.md) for milestones, risks and decisions, and
[`docs/REPAIR_PLAN.md`](docs/REPAIR_PLAN.md) for the steps that bring the port
in line with [`docs/PORTING_GUIDELINES.md`](docs/PORTING_GUIDELINES.md).

## Licence

The port's code is MIT-licensed (see [`LICENSE`](LICENSE)). *Moje Pierwsze
ABC* and all of its content are © 1996 OPTIMUS NEXUS / “WiT & Luk”. No game
data is included in this repository or in any build; the port reads it from
your own disc.
