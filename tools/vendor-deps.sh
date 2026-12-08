#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# Tempo Drift — vendor third-party dependencies
#
# Downloads pinned, SHA-256-verified sources and builds them into vendor/:
#   - raylib 5.5   (static library, desktop platform)  -> vendor/raylib/
#   - raygui 5.0   (single header)                     -> vendor/raygui/
#
# The game's Makefile calls this automatically when no system raylib is
# found. You can also run it manually:  tools/vendor-deps.sh
#
# Environment overrides:
#   JOBS=N          parallel build jobs        (default: nproc, or 2)
#   RAYLIB_MAKE_FLAGS="..."  extra flags passed to raylib's make
# ---------------------------------------------------------------------------
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VENDOR="$ROOT/vendor"
mkdir -p "$VENDOR"

RAYLIB_VERSION=5.5
RAYLIB_SHA256=aea98ecf5bc5c5e0b789a76de0083a21a70457050ea4cc2aec7566935f5e258e
RAYGUI_VERSION=5.0
RAYGUI_SHA256=0f194c4a5e837c0930aca0b6315db45d00f76fa0052d841eea94598d390c39d6
# Decode-only libraries used for waveform/beat analysis of player tracks
# (playback itself goes through raylib). Pinned by SHA-256.
DR_LIBS_SHA256=c10927df088a6c055ec28091d342c0825685bba336e51f9aa2fe0155eadc7ed8
STB_SHA256=e627d0ec2601d901e98bdab3247da6264f89822bbf2d60b0c174632379277719

# Portable checksum helper (sha256sum on Linux, shasum on macOS)
check_sha256() { # check_sha256 <file> <expected>
    local file="$1" expected="$2" actual
    if command -v sha256sum >/dev/null 2>&1; then
        actual="$(sha256sum "$file" | cut -d' ' -f1)"
    else
        actual="$(shasum -a 256 "$file" | cut -d' ' -f1)"
    fi
    if [ "$actual" != "$expected" ]; then
        echo "ERROR: checksum mismatch for $file" >&2
        echo "  expected $expected" >&2
        echo "  got      $actual" >&2
        exit 1
    fi
}

fetch() { # fetch <url> <dest> <sha256>
    local url="$1" dest="$2" sum="$3"
    if [ -f "$dest" ] && check_sha256 "$dest" "$sum" 2>/dev/null; then
        echo "-- using cached $(basename "$dest")"
        return 0
    fi
    echo "-- downloading $(basename "$dest") from $url"
    if command -v curl >/dev/null 2>&1; then
        curl -fL --retry 3 -o "$dest" "$url"
    elif command -v wget >/dev/null 2>&1; then
        wget -O "$dest" "$url"
    else
        echo "ERROR: need curl or wget to download dependencies" >&2
        exit 1
    fi
    check_sha256 "$dest" "$sum"
}

# --- raygui (header-only) ----------------------------------------------------
if [ ! -f "$VENDOR/raygui/raygui.h" ]; then
    fetch "https://github.com/raysan5/raygui/archive/refs/tags/${RAYGUI_VERSION}.tar.gz" \
          "$VENDOR/raygui.tar.gz" "$RAYGUI_SHA256"
    tar -xzf "$VENDOR/raygui.tar.gz" -C "$VENDOR"
    mkdir -p "$VENDOR/raygui"
    cp "$VENDOR/raygui-${RAYGUI_VERSION}/src/raygui.h" "$VENDOR/raygui/raygui.h"
    rm -rf "$VENDOR/raygui-${RAYGUI_VERSION}" "$VENDOR/raygui.tar.gz"
    echo "-- raygui ${RAYGUI_VERSION} ready (vendor/raygui/raygui.h)"
fi

# --- decode-only libraries (analysis of player tracks) ------------------------
# dr_wav/dr_mp3/dr_flac (MIT-0) + stb_vorbis (public domain), header-only
# C libraries used to decode MP3/OGG/WAV/FLAC to PCM for beat analysis.
# Playback itself is handled by raylib music streams.
if [ ! -f "$VENDOR/decoders/stb_vorbis.c" ]; then
    fetch "https://github.com/mackron/dr_libs/archive/refs/heads/master.tar.gz" \
          "$VENDOR/dr_libs.tar.gz" "$DR_LIBS_SHA256"
    tar -xzf "$VENDOR/dr_libs.tar.gz" -C "$VENDOR"
    fetch "https://github.com/nothings/stb/archive/refs/heads/master.tar.gz" \
          "$VENDOR/stb.tar.gz" "$STB_SHA256"
    tar -xzf "$VENDOR/stb.tar.gz" -C "$VENDOR"
    mkdir -p "$VENDOR/decoders"
    cp "$VENDOR/dr_libs-master/dr_wav.h" "$VENDOR/decoders/"
    cp "$VENDOR/dr_libs-master/dr_mp3.h" "$VENDOR/decoders/"
    cp "$VENDOR/dr_libs-master/dr_flac.h" "$VENDOR/decoders/"
    cp "$VENDOR/stb-master/stb_vorbis.c" "$VENDOR/decoders/"
    rm -rf "$VENDOR/dr_libs-master" "$VENDOR/stb-master" \
           "$VENDOR/dr_libs.tar.gz" "$VENDOR/stb.tar.gz"
    echo "-- decode libraries ready (vendor/decoders/)"
fi

# --- raylib (static library) ---------------------------------------------------
# TD_SKIP_RAYLIB=1 downloads only the small headers (used when a system
# raylib is available).
if [ "${TD_SKIP_RAYLIB:-0}" = "1" ]; then
    echo "-- skipping raylib build (system raylib in use)"
    exit 0
fi
if [ -f "$VENDOR/raylib/lib/libraylib.a" ]; then
    echo "-- vendored raylib already built"
    exit 0
fi
fetch "https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_VERSION}.tar.gz" \
      "$VENDOR/raylib.tar.gz" "$RAYLIB_SHA256"
rm -rf "$VENDOR/raylib-src"
mkdir -p "$VENDOR/raylib-src"
tar -xzf "$VENDOR/raylib.tar.gz" -C "$VENDOR/raylib-src" --strip-components=1
# FLAC playback is off by default in raylib 5.5; the game supports FLAC, so
# the vendored build enables it (the bundled dr_flac provides the symbols).
make -C "$VENDOR/raylib-src/src" -j"${JOBS:-$(nproc 2>/dev/null || echo 2)}" \
     PLATFORM=PLATFORM_DESKTOP RAYLIB_LIBTYPE=STATIC \
     CUSTOM_CFLAGS="-DSUPPORT_FILEFORMAT_FLAC" ${RAYLIB_MAKE_FLAGS:-}
mkdir -p "$VENDOR/raylib/lib" "$VENDOR/raylib/include"
cp "$VENDOR/raylib-src/src/libraylib.a" "$VENDOR/raylib/lib/"
cp "$VENDOR/raylib-src/src/raylib.h" "$VENDOR/raylib-src/src/raymath.h" "$VENDOR/raylib/include/"
rm -rf "$VENDOR/raylib-src" "$VENDOR/raylib.tar.gz"
echo "-- raylib ${RAYLIB_VERSION} ready (vendor/raylib/)"
echo "-- all vendored dependencies ready"
