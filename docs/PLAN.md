# Project plan

This is the living plan required by `docs/PORTING_GUIDELINES.md` §9: owner decisions, milestone
status, risks, and what was dropped on purpose. Update it in the same commit as any change that
alters these. The conformance review and repair steps R0–R9 are in
[`REPAIR_PLAN.md`](REPAIR_PLAN.md).

## Owner decisions (2026-11-30)

| Topic | Decision |
|---|---|
| Platforms | Linux, Windows, Android. No macOS, no web. |
| Fidelity bar | Faithful, with enhancements. Port fixes stay on by default, but each sits behind a switch, and an "original" profile turns them all off for regression runs against the original. |
| Stack | C17, SDL3, SDL3_mixer, FFmpeg (AVI), a vendored OPL3 emulator. FluidSynth is removed. SDL3_image removed (R9): SDL 3.4's `SDL_SavePNG` writes the PNG export. |
| Licence | MIT for the port's code ([`LICENSE`](../LICENSE)). Game content belongs to its owners and is never in the repo or the packages. |
| Addon | Only project-made files, each with author and licence. Disc-derived material is built from the user's disc at run time. |
| Screenshots in docs | Allowed only as quotation in the RE docs (abc-re `docs/images/`): a few unscaled captures, each credited "© 1996 OPTIMUS NEXUS / „WiT & Luk”, quoted for analysis"; never in packages, tests or the addon (2026-11-30, amends guideline rule 2). |
| Display | RGBA, not an indexed framebuffer (2026-12-01): the disc has 160 different 8-bit palettes, so per the guidelines each bitmap keeps its own. Within a scene, 289 of 294 scenes use one palette for every bitmap and 3014 of 3042 sprites share their background's; only scene 16013 has sprite colours (9) missing from its background palette, which a 256-colour display would map to the nearest palette entry and a 16/24-bit display shows as stored, as the port does. No RLE8 bitmap skips pixels. Scaling: fit (default), integer or smooth (`scaling=` in settings.ini, F10). |
| Music | OPL3 FM emulation (what most period Sound Blaster users heard): ymfm (BSD-3) with the Freedoom GENMIDI bank (BSD-3), chosen 2026-11-30. |

## Milestones

| # | Milestone | Status |
|---|---|---|
| 1 | Skeleton, file access, bitmap decoding | Done: folder and CD image (ISO, raw MDF/BIN) back ends, own checked BMP decoder, viewer mode (R6, 2026-11-30) |
| 2 | All formats (DFM, NE resources, WAV, MIDI, AVI) | DFM, WAV, AVI done; NE cursor reader done (2026-11-30); MIDI reader done and checked against `mido` on all 16 files (2026-11-30); own BMP decoder; DFM and BMP dumps match abc-re's `dfm.py` and Pillow on all 294 scenes (R6, 2026-11-30) |
| 3 | Engine MVP, one screen end to end | Done |
| 4 | All content | Done: 294 scenes, all modules playable |
| 5 | Widgets | Done (crayon toolbar, palette, puzzle tray) |
| 6 | Polish: keyboard, cursors, settings, packaging | Partial: cursors drawn into the picture with correct colours, maze uses `LIT_*` (R5); settings file done (R6); notices in every package and in the app, package checks, decode-only FFmpeg on Windows (R9; first CI run pending) |
| 7 | Regression harness against the original | Done (R8, 2026-12-01): `tools/regress.py` compares 27 screens (`tests/regress/screens.txt`) with the original under Wine: start screens and later states (hovered word-screen train, placed puzzle piece and Skladanka parts, maze carry and drop, found difference, Zgadywanka 1 answer). All 27 match (rerun 2026-12-02); one Szczegoly screen masks two found-difference ellipses, where Wine's wide-pen ellipse rasteriser differs. The first run's two known differences (train hit boxes, hover under a still pointer) were fixed by R3. Self-consistency tests in `tests/run.sh` run on a virtual clock and repeat exactly; `tools/check` adds sanitizers and fuzzing (R7). |
| R | Repair steps R0–R9 | R0–R9 done (2026-12-01; R9's CI parts run on the next push, which also replaces `latest`: owner decision); R1.5 history rewrite waits for the owner |

## Risks

| Risk | Impact | Mitigation |
|---|---|---|
| Some game rules still come from observation, not code ("Claimed original, needs evidence" below) | Behaviour may differ from the original in untested paths | R3: trace the rules in `ABC.EXE`, label the evidence |
| Pixel comparison covers 27 screens, mostly start states | Differences in other states (hover, finished games, video) go unnoticed | Extend `tests/regress/screens.txt` as R3 traces each rule; run `tools/regress.py` after every milestone |
| Output latency is taken as one device buffer (`SDL_GetAudioDeviceFormat`); the OS mixer's own latency is not reported | Picture can lead the sound by the system latency (tens of ms; more on some Android devices) | Measure on the Android test devices; add a latency setting if it shows |
| Delphi 1 NE decompilation is hard; tool support is uncertain | R3 is slow | Start from DFM event-handler names and strings; trace only the rules the port needs |
| Git history still contains the removed OGG and addon files; the public `latest` release holds them until the next push | Disc-derived content stays downloadable | The next push replaces `latest` with checked packages (owner decision 2026-12-01: CI job unchanged); the history rewrite waits for the owner (R1.5) |
| Original disc data exists only as the owner's local image (`ABC.mdf`), outside the repository | Tests can't run without it | Keep a backup of the image; the extracted tree for `tools/regress.py` can be rebuilt from it with `docs/abc-re/tools/mdf2iso.py` and `bsdtar`/`xorriso` (`extract_mdf.sh`) |

## Dropped on purpose

- CD-drive detection and the 256-colour display check (the original refuses lower depths).
- The original `ABC.INI` data path (`Glowny=`): replaced by `settings.ini` under
  `SDL_GetPrefPath()` and a first-run dialog (R6, 2026-11-30); still read by development builds only.
- GDI printing: replaced by PNG export (a port addition).
- Installer (`INSTALUJ.EXE`), `AUTORUN.EXE`, `DEMO.EXE`, and Video for Windows redistributables
  (`VFW/`).
- The pre-rendered MIDI OGGs and disc-derived addon files (2026-11-30).

## Behaviour: original, port fixes and port additions

The fidelity decision requires every change from the original to be switchable. This is the
single list of how the port behaves where that is not obvious from the data; README links here.
Each item is listed once, in the group its evidence puts it in.

### Port fixes

Switchable, on by default (`src/fixes.c`; `abc-sdl --list-fixes` shows each with the basis of its
off-state: data, traced, observed or unverified). `--original` turns them all off; single ones are
`fix.NAME=0|1` in `settings.ini` or `fix NAME on|off` in scripts.

- **`iglo` (data):** the I word arrows are re-linked through IGLO (3046), with the arrow click
  sounds re-pointed to IGLO's own `46cm`/`46ck`. The I letter playground gets a hotspot over the
  baked igloo: hovering it shows the IGLO word-screen object's hover picture (`FRM/3046.FRM`
  `rzecz`) scaled into the igloo's place in the scene's palette, with the needle of the IGŁA word
  screen (`FRM/3047.FRM`) drawn over the scene's own needle, and plays that object's 0.3 s cue;
  clicking it opens IGLO. The picture is rebuilt from the user's disc by `build_iglo_hover` in
  `src/scene.c`.
- **`yeti-arrows` (data):** YETI is the only Y word, so its two arrow hotspots (which point back
  at 3135) are inactive; the arrow artwork baked into `tlo` stays visible. The six fallback
  hotspots of the Y letter scene (2023) are hidden and inactive.
- **`reused-clips` (data):** words 6 and 135 do not play the unrelated `9_2.AVI` (the ladybird)
  through their photo buttons.
- **`duplicate-take` (data):** the syllable strips of 3030 and 3070 name only one take, and
  JAMNIK's (3053) names `53sm` twice; the K/M sibling WAV is loaded as the other take.
- **`entry-audio` (traced off-state):** a word arrow's recording is not cut by the scene change
  (the original's `TWavePlayer` stops it when the form is freed, 1010:2435).
- **`reset-rules` (unverified):** `kReset` speaks the same rules cue as HELP instead of its own
  hover phrase.
- **`sok` (unverified):** exactly three of the six SOK items count. Correct picks fill the glass
  with the matching juice; wrong picks show the upside-down empty glass but do not count. After
  completion the valid fruits stay clickable and refill the glass.
- **`foka` (unverified):** only the two seals with letter-bearing balls (`o4`, `o5`) count; wrong
  balls show the no-ball patch and do not play the correct-object explanation; the two correct
  seals use `s03dz` as the completion cue.
- **`owoce` (unverified):** each correct OWOCE fruit uses its own click sample (`29a`–`29c`); the
  generic `waveOK` is used only for Zgadywanka 4 items without a per-item voice.
- **`szczegoly` (traced off-state):** found differences are hit-tested against the ellipse
  inscribed in the `x/y` rectangle; the original tests the whole rectangle.
- **`colour-edges` (unverified):** the colouring flood fill also recolours the anti-aliased grey
  edge pixels, so fills meet the ink without a light rim.

### Original behaviour, traced in `ABC.EXE`

R3, 2026-12-01; addresses in `docs/abc-re/docs/08-traced-engine.md`. These are unconditional;
several of them (voice alternation, no auto-return, Zgadywanka 1–4 cues, puzzle cues, one voice at
a time, the maze exits, TV buttons released) were port fixes before R3 found them in the code.

- **Train:** wagon hot spots and edge scrolling from `TPrzesunBMP`'s `_Obl*`, `_MarginesX` and
  `_MaxXSpeed` (1010:0b00/0e82).
- **Hover** changes only on mouse moves (`THotSpot`/`TImageHotSpot`, 1018:1bc6, 1d31, 1da1, 248b).
- **Drawing** (1018:138b): a component draws by its current frame number: -2 nothing, 0 the
  background under it, -1 a `Canvas.Rectangle` (1-px black pen, `Color` brush: the red puzzle
  slots), -3/-4 a 4-px rectangle/ellipse outline in `Color` (Szczegoly's found differences), n
  bitmap frame n. Bitmaps are opaque; only components with `_BMPMapGraph[Const]` are masked, as
  (background AND mask) OR frame (1018:0ee7). There is no colour key. `_BMPMapMouse` masks are
  for hit testing only, so the A playground pineapple draws its whole replacement patch.
- **Hover paints at once** (`TZamienBMP.ToNormal/ToAbnormal` 1010:04c2/051c): a state change
  calls Paint directly (1010:0486, 1018:18a6) instead of invalidating, so the control lands over
  its later z-order siblings until the form is redrawn; ToNormal with a -2 normal frame draws the
  background instead. The word screens' big train covers the bottom of the letters above it; the
  previous hot spot turns normal before the new one turns abnormal (1018:2432).
- **`TAnimujBMP`** stepping (1000:3a9d); Win16 timers at the 55 ms tick.
- **Word title/object voices** (`THotSpot.Click` 1018:1deb): successive clicks alternate
  `_WaveClickFile2` and `_WaveClickFile` (the K and M recordings), starting with the second.
- **One voice at a time** (`TWavePlayer`, `sndPlaySound`): a new cue stops the one playing. The
  wrong-answer buzz mixing over speech is a port addition (below). MIDI runs independently.
- **Crayon toolbar** (`TWysunBMP` 1008:378f-387d): `kHelp`, `kReset`, `kPrint` and `kBack` move
  independently, each hidden with its tip visible (`_DoKiedyWsowac`), rising by `_Skok` px per
  55 ms tick while hovered; a crayon speaks its hover cue only when fully risen.
- **Puzzle** (`TfPuzzle.pClick` 1008:1509): a piece is picked by a click (its tinted tray frame
  switches to the original-colour frame) and placed by a click on its slot. A correct slot turns
  piece and slot special (frame -2): the tray shows its background and the slot the picture
  underneath. A wrong slot clears the selection and plays `WaveZle`. Each placement plays
  `WaveOK`; the long `_WaveLicznik` congratulation plays only for the last piece.
- **Counting** (`TSprawdzanie.Decrement` 1010:1c03): Szczegoly plays `wave` per difference,
  `_WaveLicznikAlarm` when one remains (MOST: `04a`) and `_WaveLicznik` after the last (`04b`).
  Zgadywanka 2 plays the object's cue per correct pick, 3/4 the short `waveOK`, and the longer
  `_WaveLicznik` only at completion.
- **No auto-return:** no game form leaves by itself; a solved game stays on screen until `kBack`
  (or the train icon).
- **Zgadywanka 1** (1000:36ea/3716): the clicked object plays its own cue (`1d` for the correct
  record, `1a/1b/1c` for the distractors) and starts `AnimOK` or `AnimZle`. No counter.
- **Zgadywanka 3** (1000:3054/30cd): a left silhouette is selected (its red-outline abnormal frame,
  `wave`); a right object pairs only if its partner is selected, which turns both special and
  locks them (`waveOK`, the counter). Anything else plays `WaveZle` and keeps the selection.
- **Maze** (`TLabirynt` 1008:02a5): moving the pointer over the resting letter on the path picks
  it up (the cursor becomes the scene's `LIT_*` letter); it follows while the pointer stays on the
  path and moves at most `_MaxPredkosc` px per move, otherwise it drops where it was. Carried into
  the good exit it shows `element`; a wrong exit drops it. The exits ignore clicks.
- **Skladanka** (`TMapowHotSpot` 1008:0dcb, `TMapowanie` 1010:1d86/1db5): a tray part toggles
  every `_MapHS` target to its special frame; parts are masked onto the scene picture. No counter,
  so no completion.
- **TV form** (1000:0afc-0ef3): a media button stops the music, releases the others and plays its
  clip; the three buttons are mutually exclusive. When the clip ends (`aviNotify` 1000:0e89) the
  buttons are released and the music starts with a new random track. (The Wine observation that a
  button stays pressed was a Wine artefact.)
- **Music** (`TRandomMediaPlayer` 1010:0350, Delphi `Random` 1058:3428/3485): `Randomize`, then
  `Random(_Liczba)` picks each track; repeats are possible.
- **Cursors** (`TLoadCursors` 1008:3355, per-control `Cursor`): the brush shows only over the
  colouring area (`HSMalowanka.Cursor = 1`); elsewhere the system arrow stands in for Windows' own.
- **Content anomalies kept as data:** word 113 does not exist; YETI is word 135, after the Z
  words; unused letter hotspots keep their fallback links to words 1/5 (except 2023, see
  `yeti-arrows`); a clip the data names but the disc lacks (`4_1`, `135_1`, `46_2`) disables its
  button, as in the original. A letter-playground object's recording continues over the word
  screen (abc-re §5.3).

### Claimed original, needs evidence

R3 must confirm or correct these.

- **Task cue on entering a game:** entering a game scene plays the same spoken cue as its HELP
  pencil (`WAV/01.WAV`, `02.WAV`, …).
- **TELEFON matching:** matching a left handset to its right phone removes the handset patch and
  shows the phone patch, a static frame swap; hit boxes are the component rectangles.
- **Layout and word-screen overlays:** `Align=alClient` backgrounds use their native 640×480 bitmap
  although several DFMs keep a stale 648×488 size; word and letter forms sit at `(0,0)`. `tlo`
  already holds the whole word, both `Aa` forms, the object, arrows, media buttons and train icon;
  the syllable strip, letter highlights, object highlight and the larger train icon are hover-only
  overlays. The syllable strip is a separate pre-rendered bitmap, slightly lighter than the baked
  title. Disabled media buttons show the flat yellow placeholder baked into `tlo`.
- **Colouring palette:** the selected colour is the bow-tie sprite and the only palette sprite
  shown (initial selection: green); swatch colours come from the centre of the chip.

### Port additions (marked, may stay on)

ESC back/quit (and dismissing a clip, which resumes the interrupted track); F11 or Alt+Enter
fullscreen; F10 scaling mode; F12 screenshot; mouse wheel and arrow keys scroll the train; the
train scroll position kept for the session; dragging a puzzle piece onto its slot; the
wrong-answer buzz mixing over speech; while a video plays its soundtrack is exclusive (speech and
SFX requests are ignored); PNG export with toast messages; `--licenses` and the Android licences
screen (R9); all touch controls (`src/touch.c`); the addon fallback directory; the IGLO photo
(`46_2.AVI` is missing from the disc) built at run time from the CC BY photo in `addon/IGLO/` and
the TV border common to the disc's photo stills (`src/recipes.c`), shown silently for 5 s; the
pause on Android background or lost audio focus, which freezes a playing clip with its soundtrack
(R4).

### Evidence from comparison and data

**Confirmed by pixel comparison under Wine (R8, 2026-12-01):** the hub (start, a gap between wagons,
the end of its travel), letters A/B/C/V, word 3001, one game of each module 10–18, and the later
states listed in milestone 7; puzzle board slots (drawn like `Canvas.Rectangle`, fixed by R8).

**Video timing (R4, 2026-12-01):** clips follow their soundtrack's clock and end at their AVI
stream length. Basis: data (AVI headers: photo clips hold pictures through null frames). Not yet
compared under Wine: when the TV buttons release after a photo clip.
