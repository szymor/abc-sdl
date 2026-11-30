# ymfm (vendored)

Yamaha FM sound chip emulator by Aaron Giles, BSD 3-Clause (see `LICENSE`).

- Source: https://github.com/aaronsgiles/ymfm
- Commit: 81aec25ccbb98f4873a255f7551ac4dadac59b4a
- Files kept: the core (`ymfm.h`, `ymfm_fm.*`) and the OPL family
  (`ymfm_opl.*`), plus `ymfm_adpcm.*` and `ymfm_pcm.*`, which the OPL file
  needs for its Y8950 and OPL4 variants.  Unmodified.

abc-sdl uses only the YMF262 (OPL3) through the C wrapper in `src/opl.cpp`.
