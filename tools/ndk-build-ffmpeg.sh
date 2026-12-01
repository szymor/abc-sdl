#!/usr/bin/env bash
# Build the small, decode-only FFmpeg subset used by the Android port
# (feature set and version: tools/ffmpeg-config.sh).
#
# Usage:
#   NDK=/path/to/ndk tools/ndk-build-ffmpeg.sh [abi ...]
# Default ABIs: arm64-v8a x86_64
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NDK="${NDK:-${ANDROID_NDK_HOME:-$HOME/Android/Sdk/ndk/28.2.13676358}}"
# shellcheck source=ffmpeg-config.sh
. "$ROOT/tools/ffmpeg-config.sh"
WORK="${TMPDIR:-/tmp}/abc-sdl-ffmpeg"
SRC="${FFMPEG_SRC:-$WORK/ffmpeg-${FFMPEG_VERSION}}"
OUT="${ROOT}/third_party/ffmpeg"
API="${ANDROID_API:-24}"

ffmpeg_fetch_source "$SRC"
if [ ! -d "$NDK" ]; then
  echo "NDK not found: $NDK" >&2
  exit 1
fi

TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
if [ ! -d "$TOOLCHAIN" ]; then
  TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/darwin-x86_64"
fi

build_abi() {
  local abi="$1" arch cpu cc cxx
  case "$abi" in
    arm64-v8a)
      arch=aarch64; cpu=armv8-a
      cc="$TOOLCHAIN/bin/aarch64-linux-android${API}-clang"
      cxx="$TOOLCHAIN/bin/aarch64-linux-android${API}-clang++"
      ;;
    x86_64)
      arch=x86_64; cpu=x86-64
      cc="$TOOLCHAIN/bin/x86_64-linux-android${API}-clang"
      cxx="$TOOLCHAIN/bin/x86_64-linux-android${API}-clang++"
      ;;
    *)
      echo "unsupported ABI: $abi" >&2
      return 1
      ;;
  esac

  local build="$WORK/build-${abi}"
  local prefix="$OUT/$abi"
  local asm_flag=""
  # The x86 assembly in this FFmpeg release is not PIC-safe for Android's
  # shared-library link.  The clips are only 320x240, so the C fallback is
  # plenty fast and avoids a second build configuration.
  if [ "$abi" = "x86_64" ]; then
    asm_flag="--disable-asm"
  fi
  mkdir -p "$(dirname "$build")"
  rm -rf "$build"
  cp -a "$SRC" "$build"
  cd "$build"

  local args=(
    --prefix="$prefix"
    --target-os=android
    --arch="$arch"
    --cpu="$cpu"
    --enable-cross-compile
    --cc="$cc"
    --cxx="$cxx"
    --ar="$TOOLCHAIN/bin/llvm-ar"
    --ranlib="$TOOLCHAIN/bin/llvm-ranlib"
    --nm="$TOOLCHAIN/bin/llvm-nm"
    --strip="$TOOLCHAIN/bin/llvm-strip"
    --sysroot="$TOOLCHAIN/sysroot"
    --enable-static
    --disable-shared
    --enable-pic
    $asm_flag
    "${FFMPEG_FEATURES[@]}"
    --extra-cflags="-O2 -fPIC"
    --extra-ldflags="-fPIC"
  )
  ./configure "${args[@]}"

  make -j"$(nproc)" >"$build.log" 2>&1
  make install >>"$build.log" 2>&1
  # Record the configure line without the machine-specific paths.
  ffmpeg_record "$prefix" "$SRC" --target-os=android --arch="$arch" \
    --enable-static --disable-shared --enable-pic $asm_flag "${FFMPEG_FEATURES[@]}"
  echo "built $abi -> $prefix"
}

if [ "$#" -eq 0 ]; then
  set -- arm64-v8a x86_64
fi
for abi in "$@"; do
  build_abi "$abi"
done
