#!/bin/bash
#
# Build the bundled libraries MPlayer CE links against (libiconv, libntfs)
# into libs/portlibs/{include,lib}, which mplayer/config.mak points at.
#
# The rest of the dependencies come from devkitPro's package manager:
#   sudo dkp-pacman -S --needed ppc-freetype ppc-zlib ppc-libfribidi
#
# devkitPro's makefiles can't handle spaces in paths, so libntfs is built
# from a temporary copy.
#
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${DEVKITPRO:=/opt/devkitpro}"
: "${DEVKITPPC:=$DEVKITPRO/devkitPPC}"
export DEVKITPRO DEVKITPPC
export PATH="$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH"

OUT="$ROOT/libs/portlibs"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/mplayer-ce-deps.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

CC=powerpc-eabi-gcc
AR=powerpc-eabi-ar
CFLAGS=(-O2 -mrvl -mcpu=750 -meabi -mhard-float -DGEKKO -w)

mkdir -p "$OUT/include" "$OUT/lib"

echo "== libiconv"
ICONV="$ROOT/libs/libiconv"
"$CC" "${CFLAGS[@]}" -DBUILDING_LIBICONV -DIN_LIBRARY -DNO_XMALLOC \
	-I"$ICONV/include" -I"$ICONV/lib" -I"$ICONV/libcharset/include" \
	-c "$ICONV/lib/iconv.c" -o "$WORK/iconv.o"
"$CC" "${CFLAGS[@]}" -DBUILDING_LIBCHARSET -DIN_LIBRARY -DLIBDIR='"/"' \
	-I"$ICONV/libcharset" -I"$ICONV/libcharset/include" \
	-c "$ICONV/libcharset/lib/localcharset.c" -o "$WORK/localcharset.o"
rm -f "$OUT/lib/libiconv.a"
"$AR" rcs "$OUT/lib/libiconv.a" "$WORK/iconv.o" "$WORK/localcharset.o"
cp "$ICONV/include/iconv.h.inst" "$OUT/include/iconv.h"

echo "== libntfs"
cp -R "$ROOT/libs/libntfs" "$WORK/libntfs"
make -C "$WORK/libntfs" wii-release
cp "$WORK/libntfs/lib/wii/libntfs.a" "$OUT/lib/"
cp "$WORK/libntfs/include/ntfs.h" "$OUT/include/"

echo "Done: $OUT"
