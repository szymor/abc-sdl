#!/usr/bin/env bash
# Download the pinned SDL3 Android archives used by android/app/build.gradle.
# The archives are not committed because they are large binary dependencies.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$ROOT/android/app/libs"
TMP="${TMPDIR:-/tmp}/abc-sdl-android-deps.$$"
mkdir -p "$DEST" "$TMP"
trap 'rm -rf "$TMP"' EXIT

# fetch_aar NAME URL COMPONENT VERSION SPDX
# Besides the .aar, keep the archive's licence texts and the names of the
# libraries inside the .aar in libs/licenses/COMPONENT/ for
# tools/make_notices.py (R9).
fetch_aar() {
  local name="$1" url="$2" comp="$3" version="$4" spdx="$5"
  local lic="$DEST/licenses/$comp"
  if [ -f "$DEST/$name" ] && [ -f "$lic/FILES" ]; then
    echo "present: $name"
    return
  fi
  echo "downloading: $name"
  curl -L --fail --retry 3 -o "$TMP/pkg.zip" "$url"
  unzip -q -o "$TMP/pkg.zip" -d "$TMP/pkg"
  cp "$TMP/pkg/$name" "$DEST/$name"
  rm -rf "$lic"
  mkdir -p "$lic"
  echo "$version" > "$lic/VERSION"
  echo "$spdx" > "$lic/SPDX"
  unzip -Z1 "$DEST/$name" | grep -E '\.so$' | xargs -n1 basename | sort -u > "$lic/FILES"
  # Licence texts anywhere in the archive or inside the .aar, flattened.
  mkdir -p "$TMP/aar"
  unzip -q -o "$DEST/$name" -d "$TMP/aar"
  (cd "$TMP" && find pkg aar -type f \( -iname 'LICENSE*' -o -iname 'COPYING*' \)) |
    while read -r f; do
      cp "$TMP/$f" "$lic/$(echo "${f#*/}" | tr '/' '_')"
    done
  if [ "$(ls "$lic" | wc -l)" -le 3 ]; then
    echo "no licence text found in $name" >&2
    exit 1
  fi
  rm -rf "$TMP/pkg" "$TMP/aar" "$TMP/pkg.zip"
}

fetch_aar "SDL3-3.4.18.aar" \
  "https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-devel-3.4.18-android.zip" \
  SDL3 3.4.18 Zlib
fetch_aar "SDL3_mixer-3.2.4.aar" \
  "https://github.com/libsdl-org/SDL_mixer/releases/download/release-3.2.4/SDL3_mixer-devel-3.2.4-android.zip" \
  SDL3_mixer 3.2.4 "Zlib; bundled decoders under the licences below"

echo "done: $DEST"
