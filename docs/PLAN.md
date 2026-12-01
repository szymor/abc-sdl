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
| 7 | Regression harness against the original | Done (R8, 2026-12-01): `tools/regress.py` compares 18 screens with the original under Wine, 16 pixel-identical, 2 known differences for R3. Self-consistency tests in `tests/run.sh` run on a virtual clock and repeat exactly; `tools/check` adds sanitizers and fuzzing (R7). |
| R | Repair steps R0–R9 | R0–R9 done (2026-12-01; R9's CI parts run on the next push, which also replaces `latest`: owner decision); R1.5 history rewrite waits for the owner |

## Risks

| Risk | Impact | Mitigation |
|---|---|---|
| Many game rules come from observation, not code (README "ambiguous data" list, transparency heuristics) | Behaviour may differ from the original in untested paths | R3: trace the rules in `ABC.EXE`, label the evidence |
| Pixel comparison covers 18 start-of-screen states only | Differences in later states (hover, drags, finished games) go unnoticed | Extend `tests/regress/screens.txt` as R3 traces each rule; run `tools/regress.py` after every milestone |
| Output latency is taken as one device buffer (`SDL_GetAudioDeviceFormat`); the OS mixer's own latency is not reported | Picture can lead the sound by the system latency (tens of ms; more on some Android devices) | Measure on the Android test devices; add a latency setting if it shows |
| Delphi 1 NE decompilation is hard; tool support is uncertain | R3 is slow | Start from DFM event-handler names and strings; trace only the rules the port needs |
| Git history still contains the removed OGG and addon files; the public `latest` release holds them until the next push | Disc-derived content stays downloadable | The next push replaces `latest` with checked packages (owner decision 2026-12-01: CI job unchanged); the history rewrite waits for the owner (R1.5) |
| Original disc data only exists locally in a file manager Trash folder | Data can be lost on a Trash purge, so tests can't run | Restore the extracted tree outside Trash, or re-extract it with `docs/abc-re/tools/extract_mdf.sh` |

## Dropped on purpose

- CD-drive detection and the 256-colour display check (the original refuses lower depths).
- The original `ABC.INI` data path (`Glowny=`): replaced by `settings.ini` under
  `SDL_GetPrefPath()` and a first-run dialog (R6, 2026-11-30); still read by development builds only.
- GDI printing: replaced by PNG export (a port addition).
- Installer (`INSTALUJ.EXE`), `AUTORUN.EXE`, `DEMO.EXE`, and Video for Windows redistributables
  (`VFW/`).
- The pre-rendered MIDI OGGs and disc-derived addon files (2026-11-30).

## Classification of README "Content fidelity" items

The fidelity decision requires every change from the original to be switchable. Each item is
listed once. "Claimed original" items say they reproduce the original but have no code evidence;
R3 must confirm or correct them.

**Port fixes (switchable, on by default; `src/fixes.c`, `abc-sdl --list-fixes`):** IGLO navigation
and hotspot (hover art rebuilt from 3046 `rzecz`, `src/scene.c`); word-arrow audio not cut by the
scene change; SOK juice scoring; OWOCE per-item audio; FOKA balls; YETI arrows made inactive; reused
clips (words 6/135) get their buttons disabled; the K/M sibling take for JAMNIK and the one-take
words; Reset speaks the rules cue; Szczegoly ellipse hit test;
colouring recolours anti-aliased edges. `--original` turns them all off; single ones are
`fix.NAME=0|1` in `settings.ini` or `fix NAME on|off` in scripts. Each records the basis of its
off-state: data (the content anomalies), traced (read in `ABC.EXE`), observed (TV release) or
unverified. R3 (2026-12-01) found that seven former fixes are the original's own behaviour and made
them unconditional: K/M voice alternation, no auto-return, Zgadywanka 1 per-hotspot cue, Zgadywanka
3 left-first, Zgadywanka 2–4 cue timing, puzzle placement cues, one voice at a time (the pencil
delay is the crayon's rise time), maze exits not being buttons; later TV buttons released when a
clip ends (`aviNotify`; the Wine observation that it stays pressed was a Wine artefact).
Corrections found while wiring them (2026-12-01): a letter-playground object's recording
continuing over the word screen is the original's behaviour (abc-re §5.3), not a fix; a clip the
data names but the disc lacks disables its button in the original too.

**Confirmed by pixel comparison under Wine (R8, 2026-12-01):** the first screen of the hub, letters
A/B/C/V, word 3001 and one game of each module 10–18; puzzle board slots (drawn like
`Canvas.Rectangle`, fixed by R8).

**Traced in `ABC.EXE` (R3, 2026-12-01; addresses in `docs/abc-re/docs/08-traced-engine.md`):** train
wagon hot spots and edge scrolling (`TPrzesunBMP`, 1010:0b00/0e82); hover only on mouse moves
(`THotSpot`/`TImageHotSpot`, 1018:1bc6, 1d31, 1da1, 248b); drawing by frame number and masks, no
colour keys (1018:138b, 0ee7); `TAnimujBMP` stepping (1000:3a9d); puzzle placement (1008:1509);
Win16 timers at the 55 ms tick; `TSprawdzanie` counting (1010:1c03); the game forms' handlers
(no form returns by itself); `THotSpot.Click` waves and K/M alternation (1018:1deb); `TWavePlayer`
(sndPlaySound, stopped when freed); `TWysunBMP` crayons (1008:378f-387d); `TLabirynt` drag
(1008:0347-0598, exits 1000:3e82/3ed3); `TRandomMediaPlayer` (Randomize + Random, 1010:0350) and
Delphi's `Random` (1058:3428/3485); the TV form (1000:0afc-0ef3); Skladanka (`TMapowHotSpot`
1008:0dcb, `TMapowanie` 1010:1d86/1db5); cursors (`TLoadCursors` 1008:3355, per-control `Cursor`).

**Claimed original, needs evidence:** task cue on entering a game; TELEFON static frame swap;
letter-playground hover patch; layout of `alClient` backgrounds at 640×480.

**Port additions (marked, may stay on):** ESC back/quit; F11 or Alt+Enter fullscreen; F10 scaling mode; F12
screenshot; mouse wheel and arrow keys scroll the train; dragging a puzzle piece onto its slot; the
wrong-answer buzz mixing over speech; PNG export with toast messages; `--licenses` and the Android
licences screen (R9); all touch
controls; the addon fallback directory; the IGLO photo built from the CC BY photo in `addon/IGLO/`
and the disc's TV border (`src/recipes.c`); the pause on Android background or lost audio focus,
which freezes a playing clip with its soundtrack (R4).

**Video timing (R4, 2026-12-01):** clips follow their soundtrack's clock and end at their AVI
stream length. Basis: data (AVI headers: photo clips hold pictures through null frames). Not yet
compared under Wine: when the TV buttons release after a photo clip.
