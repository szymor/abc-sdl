#!/usr/bin/env bash
# Build the decode-only FFmpeg shipped with the Windows package (feature set
# and version: tools/ffmpeg-config.sh) as shared DLLs, so a user can replace
# them with their own build of the same FFmpeg version (LGPL-2.1 §6).
#
# Native, in an MSYS2 MINGW64 shell (needs make, diffutils, curl, tar, xz):
#   tools/build-ffmpeg-windows.sh
# Cross-compiling from Linux with mingw-w64:
#   CROSS_PREFIX=x86_64-w64-mingw32- tools/build-ffmpeg-windows.sh
#
# Output: third_party/ffmpeg/windows-x86_64/{bin,include,lib,share}; point
# PKG_CONFIG_PATH at its lib/pkgconfig before configuring abc-sdl.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=ffmpeg-config.sh
. "$ROOT/tools/ffmpeg-config.sh"
WORK="${TMPDIR:-/tmp}/abc-sdl-ffmpeg"
SRC="${FFMPEG_SRC:-$WORK/ffmpeg-${FFMPEG_VERSION}}"
PREFIX="$ROOT/third_party/ffmpeg/windows-x86_64"
BUILD="$WORK/build-windows-x86_64"

ffmpeg_fetch_source "$SRC"
# Under MSYS2 the prefix goes into the .pc files read by the native
# (MinGW) compiler: give it as C:/... instead of /c/...
CFG_PREFIX="$PREFIX"
if command -v cygpath > /dev/null; then
  CFG_PREFIX="$(cygpath -m "$PREFIX")"
fi

target=(--target-os=mingw32 --arch=x86_64)
if [ -n "${CROSS_PREFIX:-}" ]; then
  target+=(--enable-cross-compile --cross-prefix="$CROSS_PREFIX")
fi
# The clips are 320x240 at most: the C code is fast enough, and leaving out
# the x86 assembly avoids needing nasm.
shape=(--enable-shared --disable-static --disable-x86asm)

rm -rf "$BUILD"
cp -a "$SRC" "$BUILD"
cd "$BUILD"
./configure --prefix="$CFG_PREFIX" "${target[@]}" "${shape[@]}" "${FFMPEG_FEATURES[@]}"
if ! { make -j"$(nproc)" && make install; } > "$BUILD.log" 2>&1; then
  tail -n 60 "$BUILD.log" >&2
  exit 1
fi
ffmpeg_record "$PREFIX" "$SRC" --target-os=mingw32 --arch=x86_64 "${shape[@]}" \
  "${FFMPEG_FEATURES[@]}"
echo "built windows-x86_64 -> $PREFIX"
