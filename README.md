# Ace Combat 3: Electrosphere — Windows PC recomp (Beta 1.1)

**[Download the beta from Releases](../../releases)**

This is a **public beta**: see `BETA_NOTES.md` for what to test and how to report problems.

A static recompilation of the PlayStation game *Ace Combat 3: Electrosphere* to native Windows, with:

- **Both versions** from one launcher: **Japan** (2 discs, the full story version) and **USA** (1 disc).
- **Widescreen** (16:9, 16:10, 21:9) with a genuinely wider 3D view; the HUD stays 4:3 and centred,
  and target labels follow the planes.
- **High resolution** (2x–9x the original 240 lines), multithreaded, with optional perspective-correct textures
  (on by default; `[video] perspective=0` restores the PS1's affine look) and the original pixel art.
- **English for the Japanese version**: the game's text pictures (menus, messages, mail, news, briefings, radio
  comm window) are re-drawn in English in the game's own font from your disc at build time, plus voice subtitles.
  All story text is covered: radio lines, mail, news, briefings, debriefings, the encyclopedia, labels.
- **Language packs** in the same table format (original beside translation) for both text and subtitles.
- Memory-card saves stored as standard `.mcr` card images in `saves\`.
- A **model viewer and exporter** for every 3D model in the game (glTF `.glb`).
- A **music player and exporter** ("Sound Room") for all of the game's music, saving WAV or FLAC.

Nothing from the game is included. You build it from **your own disc images**; the game code is read
from the discs and recompiled on your machine.

## Getting started

1. Unzip the release anywhere (a folder you can write to, not `Program Files`).
2. Put your own disc rips in the **`roms`** folder: `.cue` + `.bin` (raw MODE2/2352, the usual Redump-style rip).
   Japan disc 1 (+ disc 2) and/or the USA disc; subfolders are fine. They are recognised automatically.
   Disc 2 is only needed for the second half of the Japanese game.
3. Run **AC3Launcher.exe**, pick the version and options, press **Play**.

The first time you play a version, the launcher builds it from your disc (a progress window shows this; a few
minutes, once): it reads the game program from the disc, recompiles it to C, compiles that with the bundled
compiler (`compiler\zig`), and for the Japanese version renders the English text images in the game's own font.
The result (`ac3.exe` / `ac3_us.exe`, `lang\text_en.act`, `assets\font\hudfont.fnt`) stays in the folder, so later
launches start right away. **Rebuild...** in the launcher redoes it; `cache\build.log` has the details if
anything goes wrong.

`.iso`, `.chd`, `.pbp` and compressed archives are not supported: the game streams CD-XA audio and video sectors
that only a raw `.bin` keeps.

### Building by hand (developers)

`python build.py --jp1 disc1.bin [--jp2 disc2.bin] [--usa usa.bin]` does the same with Python and a MinGW-w64 GCC.
The launcher's built-in builder (`src/builder/gen_core.c`) is a C port of `recomp/discover.py`,
`recomp/recompile.py`, `tools/font_from_disc.py` and `tools/textpack.py` and produces byte-identical output;
`ac3gen` (`src/builder/gen_cli.c`) is its command-line front end.

## Launcher options

| Setting | Choices |
|---|---|
| Version | Japan (2 discs) / USA |
| Text language (Japan) | Japanese (original) / English / Custom language pack |
| Voice subtitles | Off / Radio & voiced messages / All voice (adds news, ads, intro); speaker names on/off; position |
| Display | Aspect 4:3 (original), 16:9, 16:10, 21:9; resolution native–9x; fullscreen |

## Controls

Keyboard (default) — rebindable in `ac3.ini` under `[keys]` (virtual-key codes):

| PlayStation | Keys |
|---|---|
| D-pad | Arrow keys / W A S D |
| Cross / Circle / Square / Triangle | K / L / J / I |
| L1 / R1 | Q / E |
| L2 / R2 | 1 / 3 |
| Start / Select | Enter / Backspace |

An XInput gamepad (Xbox-style) works out of the box. **F2** swaps discs (Japanese version, when the game asks
for disc 2). **F11** or **Alt+Enter** toggles fullscreen. **F4** tints everything drawn as 2D red and 3D blue (debug view for widescreen problems). **F3** shows, in the title bar, the frame rate, the work per
frame split into game and drawing time, and how many frames per second reach the screen.

### Performance settings (`ac3.ini`, `[video]`)

| Key | Default | Meaning |
|---|---|---|
| `threads` | all cores (up to 8) | Render threads for the high-resolution renderer; `1` turns threading off |
| `present` | `auto` | `auto` = OpenGL window output, `gdi` = plain GDI (if OpenGL misbehaves on your driver) |
| `smooth` | `1` | Linear filtering when the window is larger than the frame; `0` = sharp pixels |
| `vsync` | `1` | Wait for the monitor refresh when showing a frame (on its own thread, it never slows the game); `0` = off |
| `supersample` | `1` | A frame at least twice the window size (e.g. 9x on a 1080p screen) is averaged down before display: smoother edges, less GPU upload |
| `perspective` | `1` | Perspective-correct textures on 3D polygons (no texture bending on big close-up surfaces); `0` = the PS1's original affine look |
| `show_perf` | `0` | `1` = start with the F3 readout on |

The high-resolution renderer is a CPU rasterizer; frame cost scales with resolution, so if a high scale is
slow on your machine, try one step lower (3x = 720p already looks sharp at 1080p; 4x matches a 1080p screen, higher
scales are supersampled down to the window). 480-line menu screens are drawn
at the same output height as the 3D screens (e.g. 960 lines at 4x), not twice it.

## Model viewer and exporter

`AC3ModelViewer.exe` shows every 3D model in the game, read straight from the disc images in `roms\` (Japan disc
1/2 and/or USA; duplicates across discs are merged, about 1,170 models with all three discs).

- **List:** grouped as hangar aircraft, encyclopedia, mission packages, cutscene sets, menus, briefings and story
  scenes, with a search box (matches names, groups and archive paths such as `014/003`).
- **View:** textures (sharp or smooth), the game's baked shading, wireframe, back-face culling, grid, auto-rotate.
- **Export:** the current model or all of them to glTF binary (`.glb`) with their textures embedded. The files open in
  Blender and other glTF viewers; front faces +Z, up +Y, 1 unit = 1/16 m (an aircraft comes out about 15-20 m long).
  The game's per-vertex shading is kept as vertex colours, materials are unlit.
- **Controls:** left-drag orbit, right-drag pan, wheel zoom, Up/Down (or PgUp/PgDn) previous/next model,
  F frame, Space auto-rotate, W wireframe, T textures, F12 screenshot (`screenshots\`), Ctrl+E export.

`ac3modeltool.exe` is the command-line version: `ac3modeltool list <disc...>`, `ac3modeltool export <folder> <disc...>`,
`ac3modeltool one <index> <file.glb> <disc...>`.

Terrain is not included yet (it uses a separate tile format).

## Sound Room (music player and exporter)

`AC3MusicPlayer.exe` plays the game's music straight from the disc images in `roms\`, in a screen styled after the
game's HUD and drawn with the game's own fonts (read from your disc, nothing bundled).

- **Tracks:** every in-mission music track (35 on the two Japan discs, 39 on the USA disc) and the soundtrack of
  every movie. With Japan and USA discs together, music that is identical on both is listed once.
  The game has no track titles on disc, so tracks are numbered in disc order (Mission BGM 01, 02, ...).
- **Playing:** double-click or Enter to play, Space pause, Left/Right seek 5 s, click the bar to seek, Repeat loops
  the track (otherwise the list plays on). Tabs (or Tab) switch between All, Music and Movies.
- **Export:** the current track, or every track in the current tab, as WAV or FLAC (lossless, tagged), at the
  original sample rate (37.8 kHz, two tracks at 18.9 kHz). The audio is the disc's CD-XA ADPCM decoded bit-exactly;
  nothing is resampled. Trailing silence is trimmed.
- **Keys:** Up/Down select, PgUp/PgDn page, N/P next/previous, R repeat, S stop, +/- volume, F11 window size.

`ac3musictool.exe` is the command-line version: `ac3musictool list <disc...>`, `ac3musictool export <wav|flac> <folder> <disc...>`,
`ac3musictool one <index> <file.wav|file.flac> <disc...>`.

## Language packs

`lang\custom_pack_template.tsv` lists every voice line: `id`, the original Japanese, an empty `translation`
column, and the English for reference. Fill in `translation`, save as UTF-8 TSV, then pick
**Custom language pack** in the launcher and browse to the file. Lines left empty fall back to English.
Use the Latin characters the game font has (A–Z, a–z, 0–9 and common punctuation).

Text pictures: copy `lang\custom_text_template.tsv` to `mypack_text.tsv` next to your subtitle pack `mypack.tsv`
and fill in `translation` (empty lines fall back to English; `~` blanks a line). When you play with the Custom
option, the launcher renders `mypack_text.act` from it (again whenever the .tsv changes) and loads both.

## Status

Playable from boot through menus, saving and loading, and into missions on both versions.
Known gaps: analog stick is mapped to the D-pad. The translated text has
been checked as rendered images, and in game through Mission 1.
