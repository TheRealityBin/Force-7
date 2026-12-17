@echo off
rem Builds force7.exe. Needs either zig (pip install ziglang) or MinGW-w64 gcc on PATH.
setlocal
set SRC=src\platform_win32.c src\app.c src\c64.c src\apple2.c src\sid.c src\opl.c src\sndroute.c src\rewind.c src\media.c src\unzip.c src\cpu6502.c src\sidecar.c
set LIBS=-luser32 -lgdi32 -lwinmm -lshell32 -lcomdlg32 -Wl,--subsystem,windows
if not exist build mkdir build

where gcc >nul 2>nul
if %errorlevel%==0 (
  gcc -O2 -std=gnu11 -o build\force7.exe %SRC% %LIBS%
) else (
  python -m ziglang cc -target x86_64-windows-gnu -O2 -std=gnu11 -o build\force7.exe %SRC% %LIBS%
)
if errorlevel 1 exit /b 1
echo Built build\force7.exe
