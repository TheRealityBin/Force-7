#!/bin/sh
# Cross-builds force7.exe from Linux or macOS with zig (pip install ziglang).
set -e
cd "$(dirname "$0")"
mkdir -p build
python3 -m ziglang cc -target x86_64-windows-gnu -O2 -std=gnu11 -o build/force7.exe \
  src/platform_win32.c src/app.c src/c64.c src/apple2.c src/sid.c src/opl.c src/sndroute.c \
  src/rewind.c src/media.c src/unzip.c src/cpu6502.c src/sidecar.c \
  -luser32 -lgdi32 -lwinmm -lshell32 -lcomdlg32 -Wl,--subsystem,windows
echo "Built build/force7.exe"
