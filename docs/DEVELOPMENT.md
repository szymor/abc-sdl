# Development

Technical notes for working on abc-sdl. For players, see the
[README](../README.md) (in Polish).

The reverse-engineering specification this port is based on lives in the
[`abc-re`](https://github.com/szymor/abc-re/tree/master/docs) submodule
(`docs/abc-re`). Clone with `git clone --recursive`, or run
`git submodule update --init` in an existing checkout.

The examples below use `DATA=docs/abc-re/abc`, the extracted disc folder. It is
not part of the repository; point `DATA` (and `--data`) at your own copy of the
disc folder or a disc image.

## Status

| area | state |
|------|-------|
| DFM/FRM parser | complete — all **294 scenes / 6330 component streams** parse with 0 errors |
| Scene manager | complete — ID-driven navigation, 640×480 logical canvas, letterboxed scaling |
| Splash (Winietka) | complete — 4 s timer, click to skip, plays `WAV/00.WAV` |
| Train hub (Ciuchcia) | complete — wagon hot spots and edge scrolling traced from `TPrzesunBMP` (`_Obl*`, `_MarginesX`, `_MaxXSpeed`), persistent scroll position, mouse wheel, exit, credits video |
| Letter playground (Literka) | complete — hover-reveal objects, all 24 letters; touch reveals with a first tap (`src/touch.c`) |
| Word screen (Telewizorek) | complete — titles, sprites, word arrows, letter buttons, train icon, MIDI |
| Colouring book (Kolorowanka) | complete — 14-colour palette, centre sampling, line-mask flood fill, reset, PNG export |
| Puzzle | complete — click-to-place (drag is a port addition), index pairing, completion |
| Assemble (Skladanka) | complete — traced `TMapowHotSpot` toggles, map-relative images, alternative designs; no completion (the original has no counter) |
| Spot the difference (Szczegoly) | complete — paired differences, highlights, completion |
| Maze (Labirynt) | complete — traced `TLabirynt` drag, good/bad exits |
| Zgadywanka 1–4 | complete — all 35 scenes, counters and feedback |
| Audio | WAV one-shots and spoken cues (SDL3_mixer), MIDI playlists on an emulated OPL3 FM chip; one spoken cue at a time, short SFX may mix over speech |
| Video (AVI) | complete — Cinepak/MSVideo1/Indeo3 via FFmpeg into the `TEkran` rect, with audio |
| Cursors (`PEDZEL`, `LIT_*`) | read from the user's `ABC.EXE` at run time, Windows AND/XOR rule, drawn into the picture |
| Printing | exports a PNG instead of GDI printing |
| Android | Gradle/NDK port with first-run CD-data import, touch controls, decode-only FFmpeg, same OPL3 music |

Every scene was loaded and drawn in a headless pass (`--script` over all 294
IDs) without errors. Every game module was driven to completion by scripted
clicks and returned to the expected word scene.

## Development options

```
--start ID        open a specific scene (e.g. 1001 train, 3016 CYMBALKI)
--addon DIR       project-made extra assets (default: ./addon, then ../addon)
--view [NAME]     viewer: browse every bitmap of a scene ("3046"), jump to a
                  component ("3046/rzecz") or play a clip ("AVI/9_2.AVI");
                  arrows step bitmaps and scenes, Space animates frames
--shot ID         render one scene as the game draws it to a PNG and exit
--out FILE        output PNG for --shot, or for --view (one view, then exit)
--script FILE     run a script (commands: `abc-sdl --help`; see Testing)
--list-fixes      list port fixes with evidence for the original behaviour
--original        turn all port fixes off
```

Numbers are checked (`--start abc` is an error, not scene 0). Format checks
and dumps live in `abc-tool` (`self-test`, `dump-scene`, `dump-bmp`,
`dump-wav`, `dump-cursor`, `dump-midi`, `render-midi`); `ABC_DEBUG=1` makes
the game log its decisions (component draws, palette, train boxes).

Development builds (not Release) also try the original's `ABC.INI`
(`Glowny=`), `./abc` and `docs/abc-re/abc` when looking for data.

### Addon assets

Assets missing from the disc tree are looked up in an addon directory. The
default is `./addon` in the repository root (also found as `../addon` when
running from `build/`); `--addon DIR` overrides it. The disc tree always wins
when it contains the file. The addon may hold only project-made files, each
with author and licence; today that is one CC BY photo for IGLO (see
[`addon/README.md`](../addon/README.md)).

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
src/video.c     AVI demux/decode (FFmpeg), frame timing, audio extraction
src/avclock.c   clip clock: follows the soundtrack heard, pause, drain
src/font.c      tiny 5×7 bitmap font for placeholders and toasts
src/util.c      file loading, case-insensitive Windows path resolution
src/ne.c        Win16 NE resource reader (cursors from the user's ABC.EXE)
src/platform/   Android/desktop paths, content roots, audio-focus bridge
third_party/    ymfm (BSD-3), licence texts of bundled parts (licenses/), index
android/        Gradle project, content importer, Java activity/bridge
tools/          Android deps/FFmpeg builds, launcher icon, format cross-checks
                (check_formats.py, midi_dump.py), bank and photo generators
```

The format readers (util, dfm, ne, bmp, wav, midi) build as the headless
`abc_core` library, shared by the player and `abc-tool`.

## Engine

The engine mirrors the original's component semantics:

* `_BMPNumerNormal/Abnormal/Special` frame numbers (`-2` nothing, `0` the
  background, `-1/-3/-4` shapes in `Color`, 1-based bitmap frames otherwise).
* `_AutoClickChange`, `_AutoMoveChange`, `_AutoClickExit`, `_ModalResult`.
* `_WaveClickFile`, `_WaveClickFile2`, `_WaveAutoPlay`, embedded
  `_WaveNormal/_WaveAbnormal/Wave.Data`.
* `TWysunBMP` slide-in toolbar, `TAnimujBMP` frame sequences,
  `TPrzesunBMP` computed strip, `TLabirynt`, `TSprawdzanie`,
  `TMapowanie`/`TMapowHotSpot`, `TEkran`, `TRandomMediaPlayer`.

Navigation is exactly the original model: a clicked component returns
`_ModalResult` (the next scene ID), `9999` exits.

### Bitmaps and masks

BMPs are decoded by the port's own reader (`src/bmp.c`, checked against
Pillow) and uploaded as nearest-neighbour textures. 1-bpp `_BMPMap*` blobs are
parsed directly from their BMP payload so that palette quirks cannot flip the
meaning of the mask:

* the maze's collision map is indexed top-down, matching its `wejscieX/Y`
  entrance coordinates; white is walkable floor and black is wall;
* `_BMPMapMouse` masks are used for hit testing, `_BMPMapGraph[Const]` masks
  for drawing; a mask pixel is solid where it is black, whatever palette slot
  holds black (most masks use slot 1, some, such as AUTO `m4`, slot 0).

### Audio

WAV playback uses SDL3_mixer. Music is the disc's own `.MID` files, played on
an emulated Yamaha YMF262 (OPL3) FM chip, the sound most Sound Blaster owners
heard in 1996 (see `docs/PLAN.md`). `src/midi.c` reads the files,
`src/fmsynth.c` plays General MIDI on the chip with the Freedoom GENMIDI
instrument bank, and `src/opl.cpp` wraps the bundled ymfm emulator. The synth
renders into its own SDL audio stream at the chip's 49716 Hz; SDL resamples it.
Each track is played once and then followed by a randomly chosen track from
the same playlist (repeats possible), with Delphi's own `Random`, as the
original `TRandomMediaPlayer` does.

`abc-tool render-midi FILE.MID OUT.wav` renders a song offline;
`abc-tool dump-midi FILE.MID` prints its merged event list, which
`tools/midi_dump.py --compare build/abc-tool DATA/MIDI` checks against the
independent `mido` library.

### Video

AVI clips are demuxed and decoded with FFmpeg and drawn 1:1 into the scene's
`TEkran` rectangle (320×240, the clip size); the credits clip (`AUTORZY.AVI`)
plays full-screen from the train hub's rabbit. The clip's audio goes through
the same mixer as the WAVs, and the picture follows the soundtrack actually
heard (`src/avclock.c`), so a slow frame catches up instead of drifting. When
FFmpeg is unavailable at build time a placeholder card is shown.

### Cursors

The brush (`PEDZEL`) and the twelve maze letters (`LIT_C`, `LIT_D`, …) are
read by `src/ne.c` from the user's `ABC.EXE` at run time; nothing extracted
from the EXE is stored in the repository. They are drawn into the 640×480
picture with the Windows AND/XOR rule, so they scale with it; saved pictures
and screenshots leave them out.

## Content fidelity

The port follows the original's data and the rules traced in its code. Where
it differs, the change is a **port fix** (switchable, on by default) or a
marked **port addition**. `abc-sdl --list-fixes` lists the fixes with the
evidence for the original behaviour; `--original` turns them all off, and
`fix.NAME=0` in `settings.ini` turns off a single one.

The full list is in
[`PLAN.md`](PLAN.md#behaviour-original-port-fixes-and-port-additions).

## Testing

A headless regression suite lives in [`tests/run.sh`](../tests/run.sh). It
checks the parser counts, loads and renders every scene, walks the
train→letter→word→game→word flow, completes every activity that has a counter,
verifies the YETI fix, absent-clip handling and task-cue playback, checks IGLO
navigation, and plays video clips:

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

### Comparison with the original

`tools/regress.py` runs the original `ABC.EXE` under Wine on a private Xvfb
display and the port with `--original`, drives both through the screens in
[`tests/regress/screens.txt`](../tests/regress/screens.txt) and compares the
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

### Individual tools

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

Scripted interaction (headless). Common commands: `scene ID`, `move X Y`,
`click X Y`, `down/up X Y`, `wait MS`, `player X Y`, `render`, `dump`,
`shot FILE`; also touch (`tap`, `tdown`, `tmove`, `tup`), `seed N`,
`fix NAME on|off` and `stall`. `abc-sdl --help` lists them all.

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

## CI and packaging

Every push to `master` (or a manual workflow run) builds:

* Linux x86_64 (`Arch` container) — `abc-sdl-linux-x86_64.tar.gz`
* Windows x86_64 (MSYS2/MinGW) — `abc-sdl-windows-x86_64.zip`
* Android release APK (arm64-v8a + x86_64) — `abc-sdl-android-release.apk`

The Windows zip carries a decode-only, LGPL-only FFmpeg built from source
(`tools/build-ffmpeg-windows.sh`, same settings as Android's in
`tools/ffmpeg-config.sh`) as replaceable DLLs. Each package has a generated
`THIRD-PARTY-NOTICES.txt` (`tools/make_notices.py`: licences of everything
shipped, FFmpeg's configure line, and the game-content note), and
`tools/check_package.py` fails the build if a package holds a file outside its
allowlist or a library the notices don't name.

The artifacts are attached to the GitHub Actions run. A successful run also
replaces the rolling release tagged
[`latest`](https://github.com/szymor/abc-sdl/releases/tag/latest).

## Roadmap

See [`PLAN.md`](PLAN.md) for milestones, risks and decisions, and
[`REPAIR_PLAN.md`](REPAIR_PLAN.md) for the steps that bring the port in line
with [`PORTING_GUIDELINES.md`](PORTING_GUIDELINES.md).
