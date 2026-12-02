# Android port

The Android build is a normal SDL3 app with a small Java content-import
front-end.  **The APK contains no game data.**  On first launch the user
picks either a CD image of their own disc (`.iso`, `.mdf`, `.bin`), which the
engine reads in place with no copy, or the `abc/` folder extracted from it,
which the app copies into private app storage.

The `addon/` tree is embedded in the APK and replaces the private copy every
time the game starts; there is no add-on folder picker.  It may hold only
project-made files (today the CC BY igloo photo, see `addon/README.md`);
everything derived from the disc is read from the user's own data at run time.

---

## Requirements

* Android SDK 36, build-tools 36
* Android NDK **28.2.13676358** (r28c)
* JDK 17
* CMake 3.22.1 (installed in the SDK)
* Gradle wrapper 8.12 (already in `android/`)
* SDL3 3.4.18, SDL3_mixer 3.2.4 Android AARs, with their licence texts

The AARs are downloaded by:

```bash
tools/fetch_android_deps.sh
```

They are placed in `android/app/libs/` and are intentionally not committed.

## FFmpeg

The Android video path needs a small decode-only FFmpeg.  The original 210 AVI
clips use only `cinepak`, `msvideo1`, `indeo3`, and PCM `s16le`/`u8` audio.
Build it once for the ABIs you need:

```bash
NDK=$ANDROID_HOME/ndk/28.2.13676358 tools/ndk-build-ffmpeg.sh
# or a single ABI:
NDK=$ANDROID_HOME/ndk/28.2.13676358 tools/ndk-build-ffmpeg.sh arm64-v8a
```

The script downloads FFmpeg (version and feature set: `tools/ffmpeg-config.sh`,
shared with the Windows build) if necessary and writes static libraries to
`third_party/ffmpeg/<abi>/`, with a build record in `share/` for the notices.  If those libraries are absent, CMake simply
builds without video support and the existing placeholder card is used.

The build is LGPL-2.1-or-later (no GPL/non-free components, no encoders).

## Build

```bash
tools/fetch_android_deps.sh
NDK=$ANDROID_HOME/ndk/28.2.13676358 tools/ndk-build-ffmpeg.sh
cd android
./gradlew assembleDebug
# or
./gradlew assembleRelease
```

Install:

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

The APK is signed with the debug key for both debug and release builds.  Replace
the signing configuration before publishing.

## Launcher icon

The launcher icon is project-made: three toy letter blocks, A, B and C, drawn
from simple shapes by `tools/make_android_icon.py` (no font, no game data).
The script writes the legacy density-specific icons and the adaptive
foreground:

```bash
python3 tools/make_android_icon.py
```

The adaptive icon's background is the light blue in `res/values/colors.xml`,
the same colour the script uses for the legacy icons; the blocks stay inside
Android's circular safe zone.  (An earlier icon was the train from `ABC.EXE`;
it was disc-derived and has been replaced.)

## First run: choosing the CD data

The launcher activity is `SetupActivity`.

### A CD image (no copy)

Choose **Wybierz obraz płyty** and pick the image file (for example `ABC.mdf`
copied to the phone).  `DiscImageProbe` checks it in a few sector reads: a
regular, seekable file with an ISO 9660 volume in one of the layouts
`src/discimage.c` reads, and `ABC.EXE` plus `FRM/` in its root or one folder
down.  The app keeps a persistable read permission for the file.  When the
game starts, `ContentStore` opens it once per process and passes the open
descriptor as `--data /proc/self/fd/N`; `image_fopen` in `src/util.c` reads
through that descriptor (a `dup`, unbuffered) instead of reopening the path,
since a reopen on shared storage would recheck the file's permissions.  Files
that a provider hands over as a pipe (some cloud apps) are refused with a hint
to copy the image to the phone first.  If the image is moved or deleted later,
the game returns to this screen.  Choosing an image offers to delete an
earlier imported copy; importing a folder replaces a chosen image.

### A folder (copied)

1. Choose **Wybierz folder z danymi** and select the folder that contains
   `FRM/`, `WAV/`, `AVI/` and `MIDI/` (it may also be a parent folder that
   contains `abc/`).
2. The app validates the selection and shows counts/size.
3. Choose **Importuj**.  The contents are copied to:

   ```text
   /sdcard/Android/data/pl.szymor.abc/files/abc/
   ```

4. Press **Graj**.  The embedded add-on is installed automatically.

The copy is staged in `abc.importing/` and swapped into place only after it
passes validation.  An interrupted import is cleaned up on the next launch.
The app needs roughly 650 MB of free space during import (the source and the
copy coexist temporarily).

### Developer shortcut

For fast iteration you can skip the file picker and push content directly:

```bash
adb push docs/abc-re/abc /sdcard/Android/data/pl.szymor.abc/files/abc
adb shell am force-stop pl.szymor.abc
adb shell am start -n pl.szymor.abc/.SetupActivity
```

On some emulator images, shell-created directories need:

```bash
adb shell chmod -R 777 /sdcard/Android/data/pl.szymor.abc/files/abc
```

### Debug start scene

`SetupActivity` accepts an optional `start` extra and forwards it to the game:

```bash
adb shell am start -n pl.szymor.abc/.SetupActivity --es start 11002
```

Useful scene IDs: `1001` train, `2001` letter A, `3016` CYMBALKI word,
`11002` puzzle, `13022` spot-the-difference, `14016` maze.

## MIDI music

Android plays the disc's `.MID` files with the same built-in OPL3 FM synth as
the desktop builds (ymfm emulator and Freedoom GENMIDI instruments, compiled
into `libmain.so`; no SoundFont or extra download).  Pre-rendered OGGs are no
longer used: they were derivatives of the original music.  The APK carries
`assets/THIRD-PARTY-NOTICES.txt`, written at build time by
`tools/make_notices.py` (the gradle task `makeNotices`, which needs
`python3`): the port's licence, the content note, ymfm, Freedoom, the igloo
photo, FFmpeg's version and configure line per ABI, and the licence texts that
`tools/fetch_android_deps.sh` keeps from SDL's archives
(`android/app/libs/licenses/`).  The setup screen's "Licencje i prawa
autorskie" button shows it.

## UI and touch controls

* **Landscape**, 4:3 stage, letterboxed and safe-area aware.
* There is no persistent Android-only HUD or side rail; the game uses the
  whole stage, like the original and the desktop port.
* All touch handling is one mapping onto the original's mouse model,
  `src/touch.c` (a port addition); the game engine itself only knows the
  mouse, plus one "input cannot hover" flag that keeps the pencil toolbar
  raised and silences hover cues.
* **Tap** = click, aimed at the nearest component within 14 px.  **Press** =
  hover (word-screen syllables/highlights); hover-only overlays stay up for
  2.5 s after a tap.
* **Swipe/drag the train** to scroll; tapping a wagon opens it.
* **Letter playground:** the first tap on a hidden object hovers it for 5 s
  (its picture and hover sound, as with a mouse); a second tap opens its word.
* **Puzzle:** tap a piece, then tap its slot; dragging also works.
* **Maze:** tap or drag to set a destination; the letter walks there and the
  target is marked with a ring.
* Scripts can drive the mapping (`tap`, `tdown`, `tmove`, `tup`), so it is
  tested on the desktop too (`tests/run.sh`, "touch mapping").
* Android Back/gesture: closes overlays, then goes back, then requires a second
  back within 2 seconds to exit.
* Backgrounding pauses music and the game; a playing clip freezes with its
  soundtrack. Returning to the foreground resumes automatically, with no pause
  panel.
* Exported pictures (`kPrint`) are saved to the Pictures collection
  (`Pictures/Moje Pierwsze ABC`) on Android 10+.

## Content and licensing

The original CD data is © 1996 OPTIMUS NEXUS / “WiT & Luk”.  It is not part of
the APK and must be supplied by the user from their own disc.  Do not publish
a build that bundles `abc/` or anything derived from it.  The port's own code
is MIT-licensed (see `LICENSE`).
