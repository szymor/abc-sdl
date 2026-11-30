# Addon assets

Files here are looked up after the user-supplied `abc/` tree; the disc always
wins when it has the file.  The tree is copied into the Linux/Windows packages
and embedded in the Android APK.

**Only project-made files may live here, each with its author and licence
listed below.**  Nothing copied, edited, rendered or otherwise derived from the
original disc belongs here (guidelines rule 2): such material is built from the
user's disc at run time instead.

Currently empty.

## Removed (2026-11-30)

| File | Why removed | Replacement |
|---|---|---|
| `MIDI/*.ogg` | FluidSynth renders of the original MIDI music | Disc `.MID` files; vendored OPL3 synth planned (REPAIR_PLAN R2) |
| `WAV/46H.WAV` | Byte-identical copy of `_WaveAbnormal` of `rzecz` in `FRM/3046.FRM` | Read from the user's `3046.FRM` at run time |
| `OVR/2009_IGLO_hover.bmp` | Disc art hand-edited in GIMP | None; the IGLO hotspot is invisible and only plays the cue |
| `AVI/46_2.AVI` | Commons photo composited into a frame taken from a disc film | Planned: ship the photo alone with attribution, composite at run time (REPAIR_PLAN R1.2) |
