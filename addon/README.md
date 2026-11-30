# Addon assets

Files here are looked up after the user-supplied `abc/` tree; the disc always
wins when it has the file.  The tree is copied into the Linux/Windows packages
and embedded in the Android APK.

**Only project-made files may live here, each with its author and licence
listed below.**  Nothing copied, edited, rendered or otherwise derived from the
original disc belongs here (guidelines rule 2): such material is built from the
user's disc at run time instead.

| File | Author | Licence | Notes |
|---|---|---|---|
| `IGLO/igloo.bmp` | Maurizio Ceol, ["Un igloo ma non siamo in alaska ma nei pressi della Pala di Santa"](https://commons.wikimedia.org/wiki/File:Un_igloo_ma_non_siamo_in_alaska_ma_nei_pressi_della_Pala_di_Santa_-_panoramio.jpg) (via Panoramio, Wikimedia Commons) | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) | Changed: scaled from 4000×3000 to 320×240 and saved as BMP by `tools/make_iglo_photo.py`. At run time `src/recipes.c` shows it inside the TV border taken from the user's disc as the IGLO photo (`\AVI\46_2.AVI`). |

## Removed (2026-11-30)

| File | Why removed | Replacement |
|---|---|---|
| `MIDI/*.ogg` | FluidSynth renders of the original MIDI music | Disc `.MID` files played by the built-in OPL3 FM synth (REPAIR_PLAN R2) |
| `WAV/46H.WAV` | Byte-identical copy of `_WaveAbnormal` of `rzecz` in `FRM/3046.FRM` | Read from the user's `3046.FRM` at run time |
| `OVR/2009_IGLO_hover.bmp` | The 3046 `rzecz` hover picture scaled and pasted over the 2009 background in GIMP | The same steps run on the user's disc by `build_iglo_hover` in `src/scene.c` |
| `AVI/46_2.AVI` | Commons photo composited into a frame taken from a disc film | `IGLO/igloo.bmp` (photo only) plus the disc border, combined at run time by `src/recipes.c` |
