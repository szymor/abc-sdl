# Conformance review against `PORTING_GUIDELINES.md` and repair plan

*Reviewed 2026-11-30 against guidelines version 2026-11-28, at commit `16f05fb` (abc-re submodule
`2fe4ac1`). Status words: **OK** conforms, **Partial** partly conforms, **Violates** breaks a
non-optional rule or a clear "never".*

## 0. Decisions the owner has to make first

The guidelines leave these to you. Several repairs below depend on the answers, so record them at
the top of a project plan (step R0) before the rest starts.

| # | Decision | What the repo implies today | Why it matters |
|---|---|---|---|
| D1 | **Target platforms** | Linux, Windows, Android (all in CI and release) | Android stays → keep vendored-source, ranged-read VFS and touch-mapping work in scope. Web is not a target, so §6 "Web" items are skipped. |
| D2 | **Fidelity bar** | De facto *"faithful, with enhancements"*: README lists ~25 "requested fixes active by default" (IGLO relink, voice alternation, SOK/FOKA scoring, puzzle board colours, anti-alias recolouring, buttons releasing after playback, no auto-return…) | Under the default bar (pixel-identical) almost all of them must become switchable layers that are off by default. Under "enhancements" they may stay on, but must still be isolated and switchable so a regression run against the original is possible (§6 Display, last item). |
| D3 | **Language / libraries** | C11 + SDL3 + SDL3_image + SDL3_mixer + FFmpeg + FluidSynth (shared libs on desktop) | Decides whether to move to C17, drop SDL3_image/SDL3_mixer, and replace FluidSynth. |
| D4 | **Licence of the new code** | **No licence file at all**, yet binaries are published as a rolling GitHub release | Blocking for distribution; also needed to check compatibility with FFmpeg/FluidSynth (LGPL) static linking on Android. |
| D5 | **Addon content provenance** | `addon/` ships an H.264 `46_2.AVI`, a 24-bit `2009_IGLO_hover.bmp`, `46H.WAV`, and 16 OGG renders of the original MIDI | Only material the project created from scratch may stay. Anything derived from the disc (edited art, cut audio, renders) must go (rule 2). Only you know where the AVI/BMP/WAV came from. |
| D6 | **Music target sound** | FluidSynth + first SoundFont found (search list includes `SC-55` and `Roland_SC-88` SoundFonts) | Choose OPL3 FM ("what users heard") or a GM/GS SoundFont ("what the composer intended") and record it. |

### Answers (2026-11-30)

- **D1 Platforms:** Linux, Windows, Android. No macOS, no web.
- **D2 Fidelity:** "faithful, with enhancements". The port fixes stay on by default, but each one
  sits behind a switch, and an "original" profile turns them all off for regression runs (R5, R8).
- **D3 Stack:** C17 + SDL3 + SDL3_mixer + FFmpeg (for AVI) + a vendored OPL3 emulator.
  FluidSynth is removed. SDL3_image is removed if the minimum SDL3 version has PNG saving
  (`SDL_SavePNG`); otherwise it stays for the PNG export only. If SDL3_mixer can't report the
  sample frames played on a track (needed for R4), only the video soundtrack moves to a plain
  `SDL_AudioStream`.
- **D4 Licence:** MIT for the new code.
- **D5 Addon provenance:**
  - `46_2.AVI` is a Wikimedia Commons photo ("Un igloo ma non siamo in alaska…", from Panoramio)
    put into a frame taken from one of the disc's films. The frame is disc material, so this file
    can't ship as it is.
  - `2009_IGLO_hover.bmp` is disc art edited in GIMP. Derived, so it must be removed.
  - `46H.WAV` appears to be taken straight from the disc. Derived, so it must be removed.
- **D6 Music:** OPL3 FM emulation.

## 1. Findings by non-optional rule

| Rule | Status | Evidence |
|---|---|---|
| 1 Existing engine first | **Partial** | No record that ScummVM or Delphi-DFM tools were checked. Engine is data-driven over DFM (good, §1.3). |
| 2 Never commit/ship assets | **Violates** | `addon/MIDI/*.ogg` (renders of copyrighted MIDI, shipped in the APK and releases; §6 Music says never); `addon/AVI`, `addon/OVR`, `addon/WAV` of unknown provenance (D5); `src/cursors_data.h` holds cursor bitmaps extracted from `ABC.EXE` (§1.4: load them from the user's EXE at run time); `docs/abc-re/docs/images/*.png` are screenshots of the original committed to the RE repo; `.gitignore` explicitly whitelists `docs/**/*.png`. |
| 3 Rules, not translated code | **OK** | No decompiled code translated; RE spec is written prose. |
| 4 Evidence labels | **Partial** | abc-re spec says "observed under Wine" in places, but most claims carry no label and no code address. README "Content fidelity" mixes data facts, observations and wishes without saying which is which. |
| 5 Code/data define behaviour | **Violates** | README: "Where the original data is ambiguous, the port uses the observable behaviour" (Zgadywanka 1–4, Skladanka, Puzzle, Szczegoly). abc-re states several rules "were not decompiled" (`04-components.md:174,183,299`, `07-reimplementation.md:224` — "calibrate"). Transparency handling in `src/scene.c:200-345` is a set of heuristics (colour-distance ≤64 flood fills, border-connected black/magenta keys) instead of the VCL `TBitmap.Transparent`/`TransparentColor` rule. |
| 6 Format solved = consumes every byte, two readers agree | **Partial** | `dfm.c` and `abc-re/tools/dfm.py` exist, but there is no canonical dump and no `cmp` between them; `--validate` only prints counts. `dfm.c:24` silently clamps over-long reads instead of failing. BMPs are read with `SDL_LoadBMP` plus a palette-padding retry, not a checked decoder. |
| 7 Logical resolution, indexed framebuffer, scale on presentation | **Partial** | 640×480 canvas and letterbox OK. But canvas is ARGB8888, bitmaps converted to RGBA at load (palette indices lost); non-integer scaling with NEAREST (uneven pixels), no integer/smooth option; video scaled with LINEAR (`video.c:329`); hand-rolled `fit_rect`/`map_mouse` mixes window-pixel size with window-point event coordinates (wrong on HiDPI). Whether the title uses one global palette has not been recorded. |
| 8 Audio clock is master | **Violates** | `video.c:337-361` schedules frames from `SDL_GetTicks()` wall time and the audio is started separately; when late, `next_ms = now` (picture drifts rather than following audio). |
| 9 Original input first, conveniences marked | **Partial** | ESC/F11/F12 not marked as port additions; touch "reveal-first" and train drag live partly in the core (`modules.c:1314,1407-1480`, `scene_touch_reveal`) rather than mapped in the front end; pencil hover hint delayed 250 ms (port choice, not labelled). |
| 10 Milestones end with comparison against original | **Violates** | `tests/run.sh` checks the port against itself (state changes, `cmp` between two port shots). No screenshot comparison with the original under Wine, no masks, no diff report. |
| 11 Specs/notes alongside code, reproducible | **Partial** | abc-re has reproducible tools (MDF→ISO→tree, dumps). Missing: plan with status table + risks list, list of dropped features, evidence-labelled RE notes for the EXE, `CLAUDE.md`. README "Next milestones" is stale (IGLO hover already done). |

## 2. Other findings by section

**§2 Inventory** — OK: manifest/asset catalogue in abc-re, codepage handled. Missing: pressing/version
record (volume label, EXE version, hashes) in one place; per-file explanation of the WAV/MIDI orphans
listed in `assets.json` (check against EXE strings, §7).

**§3 Reading the disc** — Partial: only an extracted directory is supported; no ISO back end. Data
path search falls back to the original's `ABC.INI` `Glowny=` key and to `docs/abc-re/abc`
(`main.c:55-114`); guidelines say drop the original INI path and remember the chosen path in a
settings file under `SDL_GetPrefPath()` with a file dialog on first run. Android copies the whole
tree into app storage (allowed as fallback; a seekable image read is preferred).

**§4 Static analysis** — Violates in spirit: the EXE (Delphi 1, NE) has not been analysed for the
component classes' event handlers (`TSprawdzanie`, `TMapowanie`, `TLabirynt`, `_Obl*` geometry,
Zgadywanka scoring). Timer constants are used at nominal values; the 55 ms Win3.x tick is not
considered.

**§5 Dynamic analysis** — Partial: Wine harness exists (`abc_run.py`, 24-bit X + colour patch).
Known Wine differences and the effect of the one-byte patch are not listed as masks; no second oracle.

**§6 Architecture**
- Build: `-Wall -Wextra -Wno-unused-parameter`; missing `-Wpedantic -Wshadow`; `C_EXTENSIONS ON`.
  Shared SDL3_image/SDL3_mixer/FluidSynth/FFmpeg on desktop, not vendored.
- No headless core: one executable, `--validate` still initialises SDL video/window. No tool
  executable, no viewer mode (show any bitmap/animation by name).
- Main loop is non-blocking per frame (good for Android) but not SDL main callbacks; the script
  runner blocks with `SDL_Delay` on real time.
- Cursors: monochrome `SDL_CreateCursor` not scaled with the presentation (tiny at 2–3×);
  AND=1/XOR=1 inversion not verified; maze `LIT_*` cursors unused (sprite instead); data embedded in
  repo.
- MIDI: FluidSynth shared library desktop-only; Android plays the shipped OGG renders instead
  (per-platform divergence and a rule-2 violation). Soundfont search includes SC-55/SC-88 dumps.
- Random: `srand(SDL_GetTicks())` + `rand()` (`audio.c:50,233`); the original's generator (Delphi
  `Random`/`RandSeed`) not reproduced; no fixed-seed mode.
- Text: 5×7 ASCII toast font for port messages ("ZAPISANO OBRAZ…") — a port addition, should be marked.

**§8 Testing** — Partial: layer 3 (headless scripted screens) exists. Missing layer 1 (Python vs C
dump `cmp`, BMP pixels vs Pillow), layer 2 as a dedicated self-test, layer 4 (virtual clock, fixed
seed: current `wait` sleeps in real time), layer 5 (regression vs original), one `tools/check`
command, ASan/UBSan, fuzzing of `dfm.c`.

**§9 Process/packaging** — No licence; no third-party licence notices in packages (FFmpeg, SDL,
FluidSynth, any SoundFont); release currently bundles the OGG renders. No statement in packages that
content belongs to its owners (README only).

## 3. Repair plan

Ordered by risk. Each step ends with its own check, per rule 10.

### R0 — Record decisions (blocking, ½ day)
Answer D1–D6, write `docs/PLAN.md` with: decisions, milestone status table, risks list, "dropped on
purpose" list (CD check, `ABC.INI` data path, GDI printing, 256-colour check, installer), and the
classification of every README "Content fidelity" item as *original*, *port fix (switchable)* or
*port addition*. Add `LICENSE` (D4). Add `CLAUDE.md` pointing to the guidelines, specs, plan and
commands. Fix stale README milestones.

*Status 2026-11-30: done. Added `docs/PLAN.md`, `LICENSE` (MIT) and `CLAUDE.md`; fixed the README.*

### R1 — Remove committed/shipped original-derived material (urgent)

*Status 2026-11-30:*
- *Steps 1–4 are done in the working tree:*
  - *The OGGs, the three addon files, `cursors_data.h`, `extract_cursors.py` and `render_midi.py`
    are removed.*
  - *Cursors are read from the user's `ABC.EXE` by `src/ne.c`. All 13 are byte-identical to the
    old header.*
  - *The IGLO hover cue is read from `3046.FRM`.*
  - *Android deletes its old bundled addon on upgrade.*
  - *The abc-re screenshots were removed, and the `.gitignore` PNG whitelist is gone. Later the
    owner allowed them back as quotation (PLAN.md, "Screenshots in docs"): the six images are
    restored in abc-re with credits; the splash stays an 800×600 capture, the train hub is
    cropped from its black 800×600 border to the 640×480 game screen.*
- *Not done yet:*
  - *Step 2's IGLO photo is back as a recipe (2026-11-30): `addon/IGLO/igloo.bmp` is the Commons
    photo (CC BY 3.0, Maurizio Ceol) scaled to 320×240 by `tools/make_iglo_photo.py`;
    `src/recipes.c` takes the TV border common to the disc photo stills at run time and puts the
    photo inside it. It matches the removed AVI apart from codec noise.*
  - *The IGLO hover art is back as a recipe (2026-11-30). As the owner pointed out, it is the
    hover picture of the IGLO word-screen object (3046 `rzecz`), which the first search missed
    because it was scaled. `build_iglo_hover` in `src/scene.c` cuts the block out along its
    outline, scales it to 170×115 at (7,−1) in the hotspot, maps colours to the 2009 palette and
    draws the IGŁA word screen's needle (`3047.FRM` `tlo`) over the scene's own needle, as the
    owner did. The needle is mapped onto the scene needle's exact shape and sampled only between
    its black outlines, so no background shows beside it. About 61% of pixels are identical to the
    removed BMP; the rest are along outlines, where GIMP interpolated while scaling.*
  - *Missed by the first pass: the Android launcher icons were made from the `ABC.EXE` MAINICON.
    Fixed (2026-11-30): `tools/make_android_icon.py` now draws a project-made icon (A, B, C
    letter blocks) from shapes, and `android/icon/ic_launcher_32.png` is removed.*
  - *Step 5 (the release) and an optional history rewrite in both repos wait for the owner.*
1. Delete `addon/MIDI/*.ogg` from the repo and from APK/desktop packaging; stop the release job from
   publishing them. Keep `tools/render_midi.py` only as a local dev aid, or delete it.
2. Following D5, remove all three addon files and build the same results from the user's disc at
   run time:
   - `46H.WAV`: find the disc file it was copied from (hash match), then point the IGLO hover cue
     at that file through a small alias table in code.
   - `2009_IGLO_hover.bmp`: write the GIMP edit down as a recipe (source bitmap, crop, offsets,
     pixel or palette operations) and apply it in code to the user's disc art. If the edit can't be
     written down, drop the hover art and keep only the hotspot.
   - `46_2.AVI`: ship only the Commons photo, with its author, licence and source URL in
     `addon/README.md`. Check that file's licence; Panoramio uploads are usually CC BY-SA 3.0,
     which requires attribution and share-alike for the photo, not for the MIT code. At run time,
     take the frame from the disc film, composite the photo into it and show it as a still. Drop
     the H.264 AVI.
   - If any source is missing from the user's disc, turn off the IGLO enhancement and log that it
     is off.
3. Replace `src/cursors_data.h` with a run-time NE resource reader (`RT_CURSOR`/`RT_GROUP_CURSOR`
   from the user's `ABC.EXE`); delete the header and `tools/extract_cursors.py`.
4. Remove `docs/abc-re/docs/images/*.png` from abc-re (and consider rewriting its history, since the
   repo is public); drop `!docs/**/*.png` from `.gitignore`.
5. Rewrite the published `latest` release without the OGGs.
*Check:* `git ls-files` contains no media derived from the disc; a release archive contains none.

### R2 — Music without renders (depends on D3, D6)

*Status 2026-11-30: done.*
- *Emulator: ymfm (BSD-3) YMF262, vendored unmodified in `third_party/ymfm/` behind a C wrapper
  (`src/opl.cpp`); the build gains C++17 for those files only.*
- *Instruments: Freedoom GENMIDI (BSD-3), 128 GM + 47 percussion OPL patches, compiled in as
  `src/genmidi_freedoom.h` by `tools/make_genmidi.py`, which reads Freedoom's table and SBI files as
  data (no Freedoom code is run). No Windows 3.x FM driver bank with clear provenance exists.*
- *`src/midi.c` reads the files (bounds-checked, fails with a message), `src/fmsynth.c` plays GM on
  the OPL3 (18 two-op channels, oldest-voice stealing, CC7/10/11, pitch bend, OPL3 L/R panning),
  one sequencer on all platforms. FluidSynth, the SoundFont search and the OGG file mode are gone.
  Android has music again.*
- *Correction to this step: the 16 disc files are plain General MIDI (notes on channels 1–9 only,
  no channel 10, no MPC base-level channels 13–16), so they are played as GM with no channel filter.*
- *Check done: `tools/midi_dump.py --compare` against `mido` matches all 16 files (ticks, bytes,
  times within 1 µs); `tests/run.sh` parses all 16, checks an offline render is audible and not
  clipped, and runs the `mido` comparison when `mido` is installed.*
- *Still open: the playlist rule is the port's (random next track, no immediate repeat); tracing
  `TRandomMediaPlayer` moves to R3. Volume/velocity use the usual 40·log10 GM curve, not a traced
  driver curve. Music level (`MUSIC_GAIN` in `src/audio.c`) needs a listening check.*

D6 is OPL3 FM. Vendor an OPL3 emulator as source behind a small synth interface (note on/off,
controller, program, render N frames). ymfm (BSD-3) is the light choice; libADLMIDI on Nuked-OPL3
(LGPL) has ready GM banks but is LGPL and heavier. Write one MIDI sequencer in the port, the same on
all platforms, and render into an SDL audio stream. Remove FluidSynth and the SoundFont search.
Choose an instrument bank whose origin and licence are clear, ideally the Windows 3.x FM driver
patch set if one with clear provenance exists, and record the choice. Play only the base-level
channels 13–16 of MPC dual-format files. Reproduce the playlist rule from the `TRandomMediaPlayer`
code, not by assumption. Optional port addition: a setting for the user's own `.sf2` later.
*Check:* event-stream dump vs Python `mido` for all 16 MIDI files.

### R3 — Static analysis of `ABC.EXE` for the unexplained rules
Set up Ghidra for Delphi 1 NE (check whether IDR/other Delphi tools support Delphi 1; use the DFM
event-handler names to find methods). Trace and write down, with `segment:offset` + NE segment:
VCL bitmap transparency, `TSprawdzanie` counting, `_Obl*` geometry, Zgadywanka 1–4 and Skladanka
scoring, `TMapowanie`, `TLabirynt` collision, `TWysunBMP` timing, `TRandomMediaPlayer`, cursor
selection, `Random` seeding. Label each rule in abc-re with its evidence. Re-label every README
behaviour claim. Fix code that disagrees, replacing heuristics in `scene.c:200-345` with the traced
rule.
*Check:* each rule has code evidence and a matching Wine observation.

*Status 2026-12-01: part 1 done.* Ghidra runs headless on a scratch project (the GUI's own project
is left alone); published-property RTTI gives every custom field's offset, the VMT and dynamic
method tables give the handlers, and import thunks are named from the NE import table. Traced and
fixed, each checked against Wine by `tools/regress.py`:
- `TPrzesunBMP` (train): wagon hot spots from `_Obl*` (1010:0b00), edge-scroll speed
  `Round(d/_MarginesX*_MaxXSpeed)` kept until the next move over the strip, timer tick
  (1010:0e82); the click opens the wagon of the last mouse move.
- Hover: changed only on `WM_MOUSEMOVE` (`THotSpot.MouseMove` 1018:1bc6, MouseIn 1018:1d31,
  MouseOut 1018:1da1 sent by `TImageHotSpot` 1018:248b/2432); the port no longer polls it.
- Drawing (`THotSpot.Paint` 1018:138b, `SetFrame` 1018:103c): frame numbers -2/0/-1/-3/-4/n,
  masks only with `_BMPMapGraph[Const]` as (background AND mask) OR frame (1018:0ee7); all colour
  keys removed (magenta keying never fired on the disc; black and corner keys were guesses).
- `TAnimujBMP` (1000:3a71/3a9d/3a43): frame list stepping, last frame on stop.
- Puzzle (`TfPuzzle.pClick` 1008:1509): piece and slot turn special; nothing is moved.
- Win16 timers run at the 55 ms tick (`clock_win16_period`).
*Part 2 done (same day):* forms' published method and field tables give every handler; traced
`TSprawdzanie.Decrement` (1010:1c03), all game forms (no form returns by itself: auto-return was a
port invention), `THotSpot.Click` (waves, K/M alternation starting with file 2), `TWavePlayer`
(sndPlaySound: one sound at a time; freeing the form stops it), `TWysunBMP` crayons (cue when
fully risen), the `TLabirynt` drag (pick up by moving over the letter on the path, drop when off
the path or faster than `_MaxPredkosc` per move; exits 1000:3e82/3ed3), `TRandomMediaPlayer`
(Randomize before each `Random(_Liczba)`, repeats allowed) and Delphi's `Random`
(`RandSeed*$08088405+1`, split into 16-bit steps at 1058:3485, which is why the 32-bit constant
was not found). Masks: black is solid, whatever its palette index. Seven former port fixes were
the original's behaviour and are now unconditional; the maze, crayons, Zgadywanka 3 and the music
picks follow the code.
*Part 3 done (same day):* the TV form (media buttons released and a new random track when a clip
ends, `aviNotify` 1000:0e89; the `tv-release` fix removed, its Wine observation being an
artefact), Skladanka (every `_MapHS` part toggles to the hot spot's special frame; parts are
masked onto the scene picture, with the OR pixels computed; no counter, so no completion),
cursors (`TLoadCursors` 1008:3355 with `OdNumeru`; the control under the pointer selects the
cursor). R3 is done; what remains unverified is listed in PLAN.md.

### R4 — Video on the audio clock

*Status 2026-12-01: done.* `src/avclock.c` keeps each clip's clock. While the soundtrack plays,
clip time is the audio heard: the SDL_mixer track's position (`MIX_GetTrackPlaybackPosition`,
so D3's fallback to a plain `SDL_AudioStream` was not needed) minus one device buffer of output
latency. The game clock moves it on between mixer steps, by at most that latency. After the sound
drains, or for a silent clip, it continues on the game clock. Pause freezes it, and it never runs
backwards. `src/video.c` decodes every frame in order (Cinepak frames are deltas, so the picture
state skips none) and shows the newest frame that is due, so a late tick catches up instead of
drifting. A clip ends at its stream length and not before its soundtrack. 96 of the 113 photo clips
(`*_2.AVI`) hold their pictures through AVI null frames: 16_2.AVI has pictures at 0 and 5 s of
10 s, and the old player stopped it at 6 s. Every `TEkran` is 320×240 and the credits clip is
640×480, so clips are drawn 1:1, with nearest scaling (and a point-sampled pixel conversion)
otherwise. The port pause (Android background, audio focus) now freezes a clip with its
soundtrack instead of closing it. Scripts run the clip clock on the virtual clock, so runs repeat
exactly. Checks: `abc-tool unit` (clock cases: buffer steps, audio stall, slow frame, audio
ahead, drain, pause); in `tests/run.sh` a scripted TV clip with a 700 ms `stall` shows exactly
ffmpeg's frame (`framemd5`) for the clip time at three points. That check fails with the old
one-frame-per-tick catch-up. Played on a real device, the picture stayed within about 20 ms of
the sound.
Derive the current frame from audio actually played (`submitted − queued − latency`), continue on
wall time after audio drains, pause freezes the clock; never skip frames in picture state. Use
nearest scaling, or native size if the `TEkran` rect equals the clip size.
*Check:* scripted playback with a fake slow frame shows no drift; frame hashes vs a Python/ffmpeg
reference.

### R5 — Display and input fidelity

*Status 2026-12-01: done (port-fix switches; display decision and scaling; cursors; touch).*
Part 4: all gesture logic left the engine for `src/touch.c` (reveal-first taps with a 5 s hover
hold, 2.5 s overlay hold, 14 px tap slop through `scene_click_hit`, train drag through
`modules_train_scroll_to`, maze target as a pointer that stays after the finger lifts, its ring);
the engine keeps one neutral flag, `no_hover`, for two marked aids (raised pencils, no hover
cues). The engine no longer reveals an unhovered letter object on click; script `click` now
hovers first, as a real mouse does, which put the word-voice test on the true first-click take.
Scripts drive touch with `tap`/`tdown`/`tmove`/`tup`. Change for touch users: the first tap on a
letter object plays its hover sound, not the word recording (that comes with the opening tap). Part 3: the old SDL cursor path swapped black and white (the XOR bit went into SDL's
data bit); `ne_cursor_rgba` now applies the Windows AND/XOR rule (PEDZEL: 98 black, 110 white,
816 transparent; no disc cursor uses "invert"), and cursors are textures drawn into the picture,
after the PNG export so saved pictures stay cursor-free. Data shows the maze letter is a cursor:
each maze scene's `TLoadCursors` loads `LIT_<letter>` and `TLabirynt._KursorObiekt = 1` names it as
the object; the port draws that cursor at the object position (movement rule: R3).
Part 2: a palette survey settles RGBA over an indexed framebuffer (160 palettes on the disc; see
PLAN.md "Display"); presentation offers fit, integer and smooth scaling, kept in `fit_rect` because
it already respects the Android safe area, with mouse and touch mapped through the same rectangle;
ESC/F11/F10/F12/toasts are marked as port additions in the code. `src/fixes.c` lists 20 fixes with the
basis of each off-state; every fix's code path is gated; `--original` turns them all off (one,
Zgadywanka 3 left-first, has no off-path yet and stays on, with a warning); `--list-fixes`,
`fix.NAME=` in settings and `fix NAME on|off` in scripts. Tests: with `--original` the content
anomalies return (ladybird clip, IGLO unreachable), finished games return, all 294 scenes render.
(Fixes stay on by default: owner decision.)
Decide indexed vs RGBA from a palette hash over all bitmaps (record the result). If one palette:
own RLE8/8-bit DIB decoder (checked against Pillow) into an indexed 640×480 framebuffer, convert
at presentation. Switch to `SDL_SetRenderLogicalPresentation` with integer and smooth options and
`SDL_ConvertEventToRenderCoordinates`. Draw cursors into the frame (scales with the picture, keeps
inversion) and use the `LIT_*` cursors in the maze if the code says so. Move touch-specific
behaviour out of `modules.c`/`scene.c` into the front end mapping. Mark ESC/F11/F12/toasts as port
additions. Move every D2 "port fix" behind a switch (off by default under the default bar).

### R6 — Core/tool split and formats cross-check

*Status 2026-11-30: done.*
- *CMake builds a headless `abc_core` static library (util, dfm, ne, bmp, wav, midi; no SDL), the
  player on top of it, and `abc-tool` (`dump-scene`, `dump-bmp`, `dump-wav`, `dump-cursor`,
  `dump-midi`, `self-test`).*
- *`src/bmp.c` is the port's own DIB decoder (1/4/8/24 bpp, RLE8/RLE4) and the player now uses it
  instead of `SDL_LoadBMP`; all 294 scenes render pixel-identical to before. Palette indices past
  a short palette (9 bitmaps) stay black, labelled as a port rule for R3 to confirm.*
- *`src/dfm.c` is strict: any truncation, stray byte between records or value type outside Delphi
  1's `TValueType` 0–11 fails the parse with its byte offset (types 12+ never occur on the disc;
  abc-re's `dfm.py` numbers them differently from Delphi's enum, a note for abc-re). Sets are a
  separate type. `src/wav.c` checks every RIFF header before SDL_mixer sees it.*
- *Checks: `abc-tool self-test` parses all 294 scenes (6330 records), 3976 bitmaps, 2261 embedded
  and 854 loose WAVs, 16 MIDI files and the cursors, and checks that truncated copies fail with a
  message; clean under ASan/UBSan. `tools/check_formats.py` matches the canonical DFM dump with
  abc-re's `dfm.py` and every bitmap's size, palette and pixels with Pillow on all 294 scenes.
  Both run in `tests/run.sh`.*
- *C17 with extensions off, `-Wpedantic -Wshadow`: clean.*
- *CD images: `src/discimage.c` (core) reads ISO 9660 from `.iso` (2048-byte sectors) and raw
  images such as the owner's Alcohol 120% `.mdf` (2352-byte Mode 2 XA, also Mode 1 and 2448 with
  subchannel), indexes the tree (case-insensitive, `;1` and trailing `.` ignored) and reads whole
  files. `util.c` paths of the form `IMAGE|/MEMBER` reach into it, so the engine code is
  unchanged; clips go to FFmpeg from memory. From the MDF: all 294 scenes render identically to
  the folder, clips and music play, and `abc-tool self-test` passes (also on an ISO made from it).*
- *Data path: `--data`, Android's imported copy, `$ABC_DATA`, then `settings.ini` under
  `SDL_GetPrefPath()`; otherwise the system file picker opens (titled in Polish and English): a disc
  image, or `ABC.EXE` standing for its folder. The choice is checked for `ABC.EXE` and `FRM/` and
  remembered; `--choose-data` asks again. No SDL message box: its X11 version cannot draw UTF-8.
  `ABC.INI` and the checkout folders are tried only in development builds (`NDEBUG` unset).*
- *Viewer mode: `abc-sdl --view [SCENE[/COMPONENT] | AVI/NAME.AVI]` shows every bitmap of a scene
  decoded by `src/bmp.c`, unkeyed, with size, depth, palette and frames (Space animates), or plays
  a clip; `--view NAME --out FILE.png` writes one view.*
- *Command line (2026-11-30): `--validate`, `--midi-dump` and `--midi-render` moved out of the game
  into `abc-tool` (`self-test`, `dump-midi`, `render-midi`; the FM synth now lives in `abc_core`);
  `$ABC_ADDON` dropped (`--addon` covers it); number options are checked; `--help` groups playing
  and development options and lists every script command.*
- *Android image picking (2026-12-01, after R9): the setup screen also takes a CD image, kept
  with a persisted URI permission and read in place: the app passes the open descriptor as
  `--data /proc/self/fd/N` and `image_fopen` (`src/util.c`) reads through it without reopening.
  `DiscImageProbe.java` mirrors the reader's layout detection and the content-root rule; it and
  the native reader agree on the disc image, plain ISOs with the game at the root or one folder
  down, an ISO without the game and a non-image (desktop JDK with stand-ins for `android.system`).
  `tests/run.sh` reads the image through a descriptor and refuses an empty one and a pipe. Not
  yet built or run on a device.*

Split the CMake build into a headless `abc_core` library (util, dfm, NE resource reader, BMP/WAV
readers) and the player; add `abc-tool` with `dump-scene`, `dump-bmp`, `dump-cursor`,
`self-test`. Emit a canonical DFM dump from both `dfm.c` and `abc-re/tools/dfm.py` and `cmp` over all
294 scenes; BMP pixels vs Pillow. Make readers fail with a message on truncation (no silent
clamp). *Stack note (D3 decided, see §0):* the code used SDL3_image only for `IMG_SavePNG` (removed in R9); core SDL
`SDL_LoadBMP` does the decoding. SDL3_mixer is used throughout for one-shots, speech/SFX tracks and
the video soundtrack, and is not a guideline violation. FluidSynth goes away with D6. The only
changes the guidelines require are: an indexed framebuffer (core SDL `SDL_LoadBMP` already returns
INDEX8 surfaces), a bitmap decoder that can be checked byte for byte (rule 6), and audio-clock
access for R4. Add an ISO 9660 back end (and remember the path under `SDL_GetPrefPath()`, with file dialog
on first run); drop the `ABC.INI` and `docs/abc-re/abc` fallbacks from release builds. Add a viewer
mode. Compile with `-Wpedantic -Wshadow`, C17, extensions off.

### R7 — Deterministic, layered tests

*Status 2026-12-01: done.*
- *`src/clock.c`: every engine timer reads `clock_ms()`. Scripts switch to a virtual clock that
  `wait` advances in 16 ms steps without sleeping; the suite now runs in ~18 s and a script run
  twice gives identical states, music choices and pixels (tested). Script typos and bad arguments
  fail with the line number; `seed N` reseeds.*
- *Randomness: `src/rng.c` replaces `rand()` in the music playlist. (R3 later found Delphi's
  `Random` in `ABC.EXE` after all, its multiplier split into 16-bit steps, and `src/rng.c` now is
  that generator, seeded by `Randomize` from the time of day; the virtual clock's in scripts.)*
- *`tools/check`: Release suite, the suite on an ASan + UBSan build plus a leak-checked
  `abc-tool self-test`, and `--fuzz N` libFuzzer runs (`tests/fuzz/fuzz.c`, `ABC_FUZZ` CMake
  option) for the DFM, BMP, WAV, MIDI and NE readers, seeded from the disc by
  `tools/fuzz_corpus.py`. First runs: ~17 million inputs, no crash or sanitizer report.*
- *Not fuzzed: the CD image reader (file-based API).*
Virtual clock and fixed seed test mode (script `wait` advances virtual time, no sleeping);
reproduce Delphi's `Random` generator. One `tools/check` running: format cross-check, self-test,
screen scripts, under ASan/UBSan. Add a libFuzzer target for `dfm_parse` and the BMP reader.

### R8 — Regression against the original
Named screen list; script the Wine harness to reach each screen by matching content; compare the
client area with the port's (cursor hidden both sides); masks for Wine-only and patch-induced
differences; report + diff images; a deliberately wrong shot must fail. Screenshots stay
uncommitted. Run after every later milestone.

*Status 2026-12-01: done.* `tools/regress.py` with the screen list `tests/regress/screens.txt`
(18 screens: hub, letters A/B/C/V, a word screen, one game of every module 10–18, the hub at
the end of its travel). Per screen: a fresh start of the colour-patched original under Wine on a
private Xvfb, the clicks via xdotool, waiting until the picture stops changing; arrival is
checked by the window name of the expected form; the client area is compared with the port's
`--original` run of the same clicks (virtual time). The X cursor never appears in captures; the
pointer parks on a neutral spot (a Win16 form gets no event when it leaves). A built-in
self-check compares a pair that must differ and refuses to report if it matches. Report and
diff images go to `~/.cache/abc-sdl/regress/report/`. No mask was needed: the one-byte colour
patch only changes the start-up branch, and no Wine-only pixel difference showed up.
First run: 16 of 18 screens pixel-identical; findings:
- Puzzle slots were drawn with a 2-px frame outside their rectangle; the original draws them
  like `Canvas.Rectangle` (1-px black pen on the rectangle's edge, `Color` brush inside).
  Fixed.
- Train hub hit boxes (known difference, R3): the original's wagon boxes follow the strip's
  `_Obl*` properties exactly (probed): box k spans x `290+157k .. +90`, y `283..343`
  (`_OblOdPoczatku` 290, `_OblGrubosc` 90 wide, `_OblOdleglosc` 67 apart, `_OblOdBrzegu` 45
  below the strip top, `_OblDlugosc` 60 high). The port derives boxes from the strip's mask
  and opens letter A at x 384, where the original has a gap.
- Hover under a still pointer (known difference, R3): the port polls hover every frame, so a
  new scene shows the hover frame of whatever lies under the resting pointer; under Wine the
  original changes hover only on a mouse move. Confirm on real Windows before changing.
- Test-suite fix: `tests/run.sh` follows symlinks when locating files in `DATA`.

### R9 — Packaging and licences

*Status 2026-12-01: done in the repository; the Windows FFmpeg build, the Android notices task
and the package checks first run in CI on the next push (no Android SDK here, and FFmpeg's
configure is downloaded code, not run locally).*
- SDL3_image is gone (D3): the PNG export uses `SDL_SavePNG`, so SDL 3.4 is the minimum.
- `tools/ffmpeg-config.sh` holds one FFmpeg version and one decode-only feature set (AVI demuxer;
  Cinepak, MS Video 1, Indeo 3, PCM decoders; no external libraries) for Android
  (`tools/ndk-build-ffmpeg.sh`, static) and Windows (`tools/build-ffmpeg-windows.sh`, shared
  DLLs a user can replace). Both record the version and configure line and copy FFmpeg's LGPL
  text, and refuse `--enable-gpl/version3/nonfree`. The Windows zip no longer ships MSYS2's full
  FFmpeg with its GPL parts and codec libraries.
- `tools/make_notices.py` writes each package's `THIRD-PARTY-NOTICES.txt`: the game-content note,
  the port's MIT licence, ymfm, the Freedoom bank, the igloo photo (CC BY), FFmpeg, and every
  shipped library with its licence texts. CI gathers those texts from the MSYS2 package that owns
  each DLL and from SDL's Android archives. The Android build adds a line on the statically linked
  libc++. Linux lists the system libraries it uses but doesn't ship.
- Port additions: `abc-sdl --licenses` prints the notices; the Android setup screen has a
  "Licencje i prawa autorskie" button.
- `tools/check_package.py` runs on all three packages in CI. It fails on files outside the
  platform's allowlist, on addon files missing from the repository or from `addon/README.md`'s
  author/licence table, on a missing content note, and on any `.exe/.dll/.so` the notices don't
  name. Tested locally on a Linux package, and on a broken one that holds a scene file, an unknown
  library and an extra addon file.
- Static SDL on desktop: skipped (owner decision 2026-12-01).
Add third-party notices (SDL, FFmpeg configuration, synth, SoundFont) and a "content belongs to its
owners; no game data included" note to every package. Optionally build SDL statically / vendor
dependencies on desktop to match Android.

## 4. Feedback for the guidelines file
- §8 item 4 lists MS C and Borland C `rand()`; this title is Delphi 1, whose `Random` uses
  `RandSeed := RandSeed * $08088405 + 1`, confirmed in `ABC.EXE` (1058:3485, the multiply done
  in 16-bit pieces, so a search for the 32-bit constant misses it). Worth adding.
- §10 "Other engines" mentions Delphi 1 but not that its forms are DFM (`TPF0`) resources; that is
  the "engine plus data file" case and could be noted.
