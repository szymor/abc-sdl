# abc-sdl: working notes for AI agents

A C/SDL3 reimplementation of the 1996 Win16/Delphi 1 CD-ROM *Moje Pierwsze ABC*.

Read first:
- `docs/PORTING_GUIDELINES.md`: rules for the whole project. Its "Rules that are not optional"
  always apply.
- `docs/PLAN.md`: owner decisions, milestones, risks, dropped features, classification of every
  port fix.
- `docs/REPAIR_PLAN.md`: conformance review and repair steps R0–R9.
- `docs/abc-re/docs/`: format and behaviour spec (git submodule `abc-re`).

Hard rules:
- Never commit or package anything from the disc or derived from it: assets, renders, edited art,
  screenshots, extracted resources, RE databases. Read them from the user's data at run time
  (example: cursors come from `ABC.EXE` through `src/ne.c`).
- Behaviour comes from data or traced code, labelled with its evidence. Observation only finds and
  confirms it.
- Every change from the original is a switchable port fix or a marked port addition, recorded in
  `docs/PLAN.md`.

Commands (`DATA` = extracted disc tree containing `ABC.EXE`, `FRM/`, `WAV/`, `MIDI/`, `AVI/`; every
`--data`/`DATA` may also be the CD image itself, `.iso` or raw `.mdf`/`.bin`):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
```

```bash
./build/abc-sdl --data "$DATA" --validate
```

```bash
DATA="$DATA" tests/run.sh
```

```bash
./build/abc-tool self-test "$DATA" && python3 tools/check_formats.py build/abc-tool "$DATA"
```

```bash
./build/abc-sdl --data "$DATA" --view 3046/rzecz
```

```bash
SDL_VIDEODRIVER=dummy ./build/abc-sdl --data "$DATA" --mute --shot 3016 --out /tmp/3016.png
```

Layout: `src/main.c` (loop, CLI, scripts), `src/dfm.c` (Delphi DFM), `src/ne.c` (NE resources),
`src/scene.c` (components, rendering, hit tests), `src/modules.c` (per-module rules),
`src/audio.c`, `src/video.c`, `src/platform/`, `android/`, `tests/`, `tools/`.
