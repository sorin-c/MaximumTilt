#!/bin/sh
# Builds build/DSOUND.dll. Needs the 32-bit MinGW-w64 compiler
# (Debian/Ubuntu/WSL: gcc-mingw-w64-i686; MSYS2: mingw-w64-i686-gcc).
set -e
cd "$(dirname "$0")"
mkdir -p build
${CC:-i686-w64-mingw32-gcc} -O3 -msse2 -Wall -shared -static -s \
    -o build/DSOUND.dll src/maximumtilt.c src/controls.c src/menu.c src/cdmusic.c src/midi.c src/dsound.def \
    -lgdi32 -luser32 -lwinmm -ladvapi32 -Wl,--kill-at
cp config/MaximumTilt.ini build/
