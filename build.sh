#!/bin/sh
# Builds build/DSOUND.dll and build/MaximumTilt.exe. Needs the 32-bit MinGW-w64 compiler
# (Debian/Ubuntu/WSL: gcc-mingw-w64-i686; MSYS2: mingw-w64-i686-gcc).
set -e
cd "$(dirname "$0")"
mkdir -p build
${CC:-i686-w64-mingw32-gcc} -O3 -msse2 -Wall -shared -static -s \
    -o build/DSOUND.dll src/maximumtilt.c src/controls.c src/menu.c src/cdmusic.c src/midi.c src/dsound.def \
    -lgdi32 -luser32 -lwinmm -ladvapi32 -Wl,--kill-at
cp config/MaximumTilt.ini build/

# The launcher, with the two files above inside it.
RC=${RC:-i686-w64-mingw32-windres}
$RC -I launcher launcher/launcher.rc build/launcher.o
${CC:-i686-w64-mingw32-gcc} -O2 -Wall -static -s -municode -mwindows -DUNICODE -D_UNICODE \
    -D_WIN32_WINNT=0x0601 -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES \
    -o build/MaximumTilt.exe launcher/main.c launcher/controls_window.c launcher/pad.c launcher/games.c launcher/source.c \
    third_party/miniz/miniz.c build/launcher.o \
    -lcomctl32 -lole32 -luuid -lshell32 -lgdi32 -luser32
rm build/launcher.o
