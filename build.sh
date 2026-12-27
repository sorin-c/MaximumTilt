#!/bin/sh
# Builds build/fulltilt1/DSOUND.dll. Needs the 32-bit MinGW-w64 compiler
# (Debian/Ubuntu/WSL: gcc-mingw-w64-i686; MSYS2: mingw-w64-i686-gcc).
set -e
cd "$(dirname "$0")"
mkdir -p build/fulltilt1
${CC:-i686-w64-mingw32-gcc} -O3 -msse2 -Wall -shared -static -s \
    -o build/fulltilt1/DSOUND.dll src/fulltilt1.c src/controls.c src/dsound.def \
    -lgdi32 -luser32 -Wl,--kill-at
cp config/MaximumTilt.ini build/fulltilt1/
