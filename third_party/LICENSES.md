# Third-party licences

abc-sdl's own code is MIT (see `../LICENSE`). Every package carries a
`THIRD-PARTY-NOTICES.txt` written by `tools/make_notices.py` (REPAIR_PLAN R9),
which `abc-sdl --licenses` prints and the Android setup screen shows. It holds:

| Part | Where | Licence | Text |
|---|---|---|---|
| ymfm (Yamaha FM emulator, Aaron Giles) | compiled into the program | BSD-3-Clause | `ymfm/LICENSE` |
| Freedoom GENMIDI instrument bank | `src/genmidi_freedoom.h` (from Freedoom's `lumps/genmidi` by `tools/make_genmidi.py`) | BSD-3-Clause | `licenses/freedoom-genmidi.txt` |
| Igloo photo (Maurizio Ceol) | `addon/IGLO/igloo.bmp` | CC-BY-3.0 | `licenses/igloo-photo.txt` |
| FFmpeg, decode-only (Windows DLLs, linked statically on Android) | built by `tools/build-ffmpeg-windows.sh` / `tools/ndk-build-ffmpeg.sh` with the settings in `tools/ffmpeg-config.sh` | LGPL-2.1-or-later | version, configure line and `COPYING.LGPLv2.1` recorded by the build |
| SDL3, SDL3_mixer and, on Windows, every MinGW DLL they need | Windows zip, Android APK | Zlib and others | gathered by CI from the MSYS2 packages and SDL's Android archives |

The Linux package uses SDL3, SDL3_mixer and FFmpeg from the system and ships
none of them. `tools/check_package.py` fails a CI build when a package holds a
file outside its allowlist, an addon file without an entry in
`../addon/README.md`, or a library the notices do not name.
