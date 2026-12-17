# Test harnesses

Linux command-line tools used during development. They are not part of the Windows build.
Most of them take a game image path and write screenshots (`.ppm`) and audio (`.raw`,
16-bit mono 44.1 kHz) to `/tmp` for checking.

| File | What it does |
|---|---|
| `cputest.c` | Runs Klaus Dormann's 6502 functional test against the CPU core |
| `headless.c` | Runs the whole app (launcher included) with scripted key presses |
| `run64.c` / `runa2.c` | Run the C64 / Apple machine directly |
| `trace64.c`, `sfxtrace.c`, `sidpc.c` | Code and SID-write tracing used to map the sound engine |
| `sidecartest.c` | Plays the C64 music and effects through the sound-only C64 |
| `woztest.c`, `ziptest.c` | WOZ disk reader and zip reader checks |

Example (headless app run, from the repo root):

    gcc -O2 -o headless tests/headless.c src/app.c src/c64.c src/apple2.c src/sid.c src/opl.c \
        src/sndroute.c src/rewind.c src/media.c src/unzip.c src/cpu6502.c src/sidecar.c -lm
