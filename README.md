# Force 7 – Windows PC Recompilation / Restoration

A native Windows version of **Force 7** (Datasoft, 1987), covering both the **Commodore 64** and **Apple IIe** releases. Made with help from Claude AI.

The game runs natively, so no emulator or system ROMs are needed. The C64 KERNAL/BASIC and Apple II Monitor/boot-PROM calls the game makes are reimplemented. **No game files are included: you need your own copy of Force 7.**

**[Download the latest release](../../releases/latest)**

## Features

- **Both versions in one launcher.** Drop in your C64 and/or Apple II files and the launcher finds and extracts every version it recognises. Zips work too, even nested ones.
- **The uncracked Apple original boots from a WOZ image.** The disk is emulated bit by bit, so the copy protection passes as it does on real hardware.
- **The C64 intro is restored.** The cracks removed the original loader. Its copyright, credits and story screens and the "User's Name" entry are rebuilt, and your name is passed into the game.
- **The C64 end-of-game panel is restored.** It shows Squadron Statistics, as described in the C64 manual.
- **Sound options:**
  - **C64:** original SID (6581 or 8580), AdLib FM, Sound Blaster (FM + digital effects) or General MIDI. Music and effects can go to different devices.
  - **Apple:** original speaker, FM or MIDI. **C64 SID** also unlocks when a C64 version is present: the Apple game then plays with the C64 version's own music and effects.
- **Controls:** XInput controller support.
- **Saves and rewind:** save states (9 slots), rewind and fast forward.
- **Extras:**
  - C64 cheats (the same patches as the D64 trainer).
  - The C64 instruction manual, when the trainer edition is present.
  - Scanlines, and a colour/green/white Apple monitor.

## Quick start

1. Download the zip from **Releases** and unzip it anywhere.
2. Put your Force 7 files in the `roms` folder, or drag them onto the window:
   - C64: `.t64` `.d64` `.prg`
   - Apple II: `.woz` (recommended) `.dsk` `.do` `.po` `.2mg`
3. Run `force7.exe`, pick a version and options, and play.

The full controls, launcher options and command-line switches are in [docs/README.txt](docs/README.txt). That file is also included in the release zip.

## Recognised releases

| Platform | Release | Notes |
|---|---|---|
| C64 | Future Projects crack (T64) | Crack intro can be skipped |
| C64 | D64 "FORCE SEVEN +" (Silicon Force / FP) | Crack intro and trainer menu can be skipped |
| C64 | D64 trainer edition "FORCE SEVEN+" | Runs through its own menus; also provides the manual |
| Apple IIe | Coast to Coast crack | Crack screen can be skipped |
| Apple IIe | Original, WOZ | Uncracked; copy protection intact |
| Apple IIe | Original `.dsk` dump | Listed but can't boot: a sector image can't hold the protection. Use the WOZ |

Other versions still run with generic settings. The launcher shows their CRC; please report it in an issue so a profile can be added.

## Help wanted

- **An uncracked C64 copy.** I own the original C64 version, and elements seem to have been removed in the cracks. I've restored what I could, but I'm not sure of everything that changed. I couldn't dump my own copy because of its copy protection. If you have an archived uncracked C64 image, please get in touch.
- **Bug reports.** Please open an issue and attach `force7.log` from the program folder; it records extraction, patches and anything unexpected.

## Building from source

The source is plain C (C11) with a Win32 front end. There are no dependencies beyond the Windows system libraries.

**Windows:** install [Zig](https://ziglang.org/) via `pip install ziglang`, or MinGW-w64 gcc. Then run:

    build.bat

**Linux / macOS** (cross-compiling with zig):

    pip install ziglang
    ./build.sh

The exe is written to `build/force7.exe`. Every push is also built automatically by GitHub Actions, and pushing a `v*` tag attaches the zip to a release.

### Layout

| Path | Contents |
|---|---|
| `src/cpu6502.*` | NMOS 6502 core, including illegal opcodes (passes Klaus Dormann's functional test) |
| `src/c64.*` | C64: VIC-II, CIA, native KERNAL/BASIC calls, T64/D64 loading |
| `src/apple2.*` | Apple IIe 128K: video modes, Disk II, WOZ bit-level reader, native Monitor calls |
| `src/sid.*`, `src/opl.*` | SID emulation and an OPL2 (AdLib) FM synth |
| `src/sndroute.*` | Splits music from effects; SID → FM / MIDI / Sound Blaster translation |
| `src/sidecar.*` | The sound-only C64 that gives the Apple version C64 sound |
| `src/app.*` | Launcher, release profiles, restored intro/end screens, cheats, saves |
| `src/rewind.*`, `src/media.*`, `src/unzip.*` | Rewind buffer, disk image parsing, zip reader |
| `src/platform_win32.c` | Window, audio, input, MIDI |
| `tools/` | Python helpers: 6502 disassembler, WOZ inspectors, font generator |
| `tests/` | Linux test harnesses (see [tests/README.md](tests/README.md)) |
| `docs/NOTES.txt` | Reverse-engineering notes: game addresses, sound engine, controls |

### Status

In this version, the game's 6502 code runs on a cycle-counted 6502 core inside the native runtime. A static 6502 → C translation of the game code is planned next.

## Legal

Force 7 is © 1987 Datasoft. This project contains no game code or data. It needs a copy of the game you own, and every file it reads comes from you.
