Ace Combat 3: Electrosphere - Windows PC recomp
Beta 1.1 (0.9.1) - public test build
================================================

Thanks for testing! This build is feature-complete for a first release but has only been played on a
handful of PCs. The goal of this beta is to find what breaks on other machines and further into the game.

QUICK START
-----------
1. Put your own disc rips in roms\ as .cue + .bin (Japan disc 1, Japan disc 2 and/or USA). Subfolders are fine.
   .iso / .chd / .pbp do NOT work: the game's voice, music and video need the raw sectors a .bin keeps.
2. Run AC3Launcher.exe, pick the version, press Play. The first Play of each version builds the game from your
   disc with the bundled compiler (1-3 minutes, once). After that it starts straight away.
3. AC3ModelViewer.exe browses and exports the game's 3D models from the same discs (no build needed).
4. AC3MusicPlayer.exe ("Sound Room") plays the game's music from the same discs and saves it as WAV or FLAC.

WHAT TO TEST
------------
- Building: does the first Play finish on your PC? (Antivirus software can slow it down or quarantine the freshly
  built game .exe; if it does, allow the AC3Recomp folder.)
- Play as far as you can, on either version. Crashes, freezes, missing sound or music, broken videos, and
  anything that behaves differently from the PlayStation original are the most useful reports.
- Saving and loading (memory cards are saves\*.mcr).
- Japanese version: disc 2 (press F2 when the game asks for the second disc).
- Japanese version in English: text that is still Japanese, cut off, overlapping, or reads wrong; subtitles that
  are missing, wrong, or appear on top of on-screen text.
- Widescreen and resolution: pieces of 3D models or scenery that are out of place, stretched, or flickering;
  HUD or menu parts in the wrong place. Press F4 and take a screenshot of the same spot: it tints everything
  drawn as 2D red and 3D blue, which tells us straight away what went wrong.
- Performance: press F3 to show frame rate and per-frame timings in the title bar. If the game runs below
  60 fps, a screenshot of that title bar plus your CPU model helps.
- Gamepads: XInput (Xbox-style) pads and the keyboard.

HOW TO REPORT A PROBLEM
-----------------------
Please include:
- Which version (Japan / USA), which mission or screen, and what you did just before.
- Your launcher settings (resolution scale, aspect, language) - or just attach ac3.ini.
- A screenshot (with F4 on for graphics problems, F3 for performance).
- If the build failed: cache\build.log
- If the game crashed or froze: missing_funcs.txt from the game folder, if it exists.
- Your Windows version, CPU and graphics card.

KNOWN ISSUES AND LIMITS
-----------------------
- Tested on real Windows by a small number of people so far; other GPUs/drivers may behave differently.
  If the picture is wrong or black, try [video] present=gdi in ac3.ini.
- The analog stick is mapped to the D-pad; there is no rebinding screen yet (keys can be changed in ac3.ini).
- Japanese version: the disc swap is manual (F2).
- The English translation has been checked in game through Mission 1; the rest was checked as rendered images.
  A few dozen subtitle lines are marked as uncertain in the translation tables.
- Widescreen shows more of the world than the game was designed for: some scenery edges (for example the
  stepped edge of the menu tunnel) are how the original looks just outside the 4:3 frame. A few 2D effects
  stay at their 4:3 positions.
- 480-line menu screens at 6x and above are heavy; 4x matches a 1080p screen, anything above is supersampled.
- A part of the game the recompiler did not see yet runs through a slower fallback and is listed in
  missing_funcs.txt - please send that file, it lets the next build include those parts.
- Sound Room: tracks are numbered, not named (the disc has no titles). Where one track ends and the next begins
  follows the disc's own stream index; if a track seems to contain two songs, or stops early, tell us its number.
- Model viewer: terrain is not included, models are listed by group and disc location (no names), and the
  viewer has no animation playback.

NOTHING FROM THE GAME IS INCLUDED
---------------------------------
The game is built on your PC from your own discs. Please don't share the built game, the cache folder or the
generated language files (lang\*.act, assets\font) - they contain data from the disc.
