# Shared settings of the decode-only FFmpeg shipped with the Android and
# Windows packages (sourced by tools/ndk-build-ffmpeg.sh and
# tools/build-ffmpeg-windows.sh; bash).
#
# The 210 AVI clips on the disc use only Cinepak, MS Video 1 and Indeo 3
# video with PCM s16le/u8 audio, so everything else is left out.  The build
# is LGPL-2.1-or-later only: no --enable-gpl, --enable-version3 or
# --enable-nonfree, and no external libraries (--disable-autodetect).
# Each build records its version and configure line in
# <prefix>/share/abc-ffmpeg.txt and copies FFmpeg's licence text to
# <prefix>/share/COPYING.LGPLv2.1; tools/make_notices.py puts both in the
# package notices.

FFMPEG_VERSION="7.1.5"
FFMPEG_URL="https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"

FFMPEG_FEATURES=(
  --enable-small
  --disable-everything
  --disable-programs
  --disable-doc
  --disable-avdevice
  --disable-postproc
  --disable-network
  --disable-autodetect
  --disable-iconv
  --disable-zlib
  --disable-avfilter
  --enable-avcodec
  --enable-avformat
  --enable-avutil
  --enable-swscale
  --enable-swresample
  --enable-protocol=file
  --enable-demuxer=avi
  --enable-decoder=cinepak,msvideo1,indeo3,pcm_s16le,pcm_u8
)

# Download and unpack the sources into $1 unless they are already there.
ffmpeg_fetch_source() {
  local src="$1"
  if [ ! -d "$src" ]; then
    echo "downloading FFmpeg ${FFMPEG_VERSION} sources..."
    mkdir -p "$(dirname "$src")"
    curl -L --fail --retry 3 -o "$(dirname "$src")/ffmpeg.tar.xz" "$FFMPEG_URL"
    tar -xf "$(dirname "$src")/ffmpeg.tar.xz" -C "$(dirname "$src")"
  fi
}

# After `make install`: record what was built for the notices.
#   ffmpeg_record <prefix> <src> <configure args...>
ffmpeg_record() {
  local prefix="$1" src="$2"
  shift 2
  mkdir -p "$prefix/share"
  {
    echo "version: ${FFMPEG_VERSION}"
    echo "source: ${FFMPEG_URL}"
    printf 'configure:'
    printf ' %s' "$@"
    echo
  } > "$prefix/share/abc-ffmpeg.txt"
  cp "$src/COPYING.LGPLv2.1" "$prefix/share/COPYING.LGPLv2.1"
  if grep -Eq -- '--enable-(gpl|version3|nonfree)' "$prefix/share/abc-ffmpeg.txt"; then
    echo "FFmpeg must stay LGPL-2.1-or-later only" >&2
    return 1
  fi
}
