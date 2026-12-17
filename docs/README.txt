FORCE 7 - Windows Recomp (v1.0.1)
====================================
Commodore 64 + Apple IIe versions of Datasoft's Force 7 (1987), running natively on
Windows. No emulator ROMs are needed or included: the C64 KERNAL/BASIC calls and the
Apple II Monitor/boot-PROM calls the game makes are reimplemented natively.

You need your own copy of the game.


SETUP
-----
1. Put your Force 7 files in the "roms" folder next to force7.exe
   (or drag and drop them onto the window). Zips are fine, even zips inside zips.
     C64:       .t64  .d64  .prg
     Apple II:  .woz  (bit-level, e.g. Applesauce / WOZ-a-Day - boots the uncracked original)
                .dsk  .do  .po  .2mg   (140K sector images)
2. Run force7.exe. Every version found is extracted to the "data" folder and listed
   in the launcher. Either or both platforms can be present.

Recognised releases (others still run, with generic settings):
  C64  - Future Projects crack (PAL, T64)             crack intro can be skipped
  C64  - D64 release, Silicon Force / FP ("FORCE SEVEN +")   same game; crack intro
         and its Normal/Trainer menu can be skipped
  C64  - D64 trainer edition ("FORCE SEVEN+")         boots through its own menus:
         instruction reader (RUN/STOP starts), Y/N cheat questions, then the
         original Datasoft name screen. Its instruction text is also extracted
         as the C64 manual (readable from the launcher).
  Apple IIe - Coast to Coast crack                    crack screen can be skipped
  Apple IIe - original, WOZ (WOZ-a-Day/Applesauce)   uncracked, copy protection intact;
         the disk is emulated bit by bit so the protection passes as on real hardware
  Apple IIe - original .dsk dump                      listed but not bootable: a sector
         image can't hold the protected data - use the WOZ instead
An unrecognised version shows its CRC in the launcher - send me that and I can add
a profile (crack skip, music/effects split) for it.


LAUNCHER OPTIONS
----------------
Version         pick C64 or Apple IIe (any version found)
Cheats (C64)    Off / infinite health / no fatigue / infinite ammo / health+ammo /
                all - the same patches the D64 release's trainer applies
Manual          READ THE C64 INSTRUCTION MANUAL (when the D64 trainer edition
                is in your roms folder)
Intro (C64)     Original screens + name entry - the original loader's copyright,
                  credits and story screens and the "User's Name" prompt (this
                  release had them stripped; they are rebuilt and your name is
                  passed into the game, e.g. CAPTAIN SMITH), then the title picture
                Title picture only / Off
                Any key / fire skips a screen; Backspace edits the name
Boot            Skip crack intro (clean)  /  Original (with crack intro)
Sound (C64)     Original SID
                AdLib            - FM music + FM effects
                Sound Blaster    - FM music + 8-bit digital effects
                General MIDI music + SID effects
                General MIDI music + FM effects
                Custom           - choose Music device and Effects device yourself
Sound (Apple)   Apple speaker / FM (AdLib/Sound Blaster) / General MIDI - FM and MIDI
                follow the game's own sound routine (pitch sweeps + effect starts)
                / C64 SID - appears when a C64 version (T64 or the "FORCE SEVEN +"
                D64) is also in your ROMS folder. A sound-only C64 runs the C64
                version's own music player and effect code; the Apple game's
                sound starts trigger the matching C64 effects:
                  shots -> C64 rifle shot     grenade -> C64 grenade
                  explosions / alien hits / human lost -> C64 noise hits
                  rescue -> C64 rescue sweep  teleport/arrival -> rising sweep
                  crew select -> short sweep  (footsteps stay silent, as on C64)
                The boot and title screens keep the Apple speaker; the C64 sound
                takes over when the game starts. Music plays at the C64's 50 Hz tempo. Sound changes take effect
                when the game is restarted. Command line: -c64sound
SID chip        6581 or 8580
MIDI port       any Windows MIDI output (Microsoft GS Wavetable, external synths...)
Display         Window x2/x3/x4 or fullscreen, optional scanlines
Monitor (Apple) colour / green / white
Rewind          on/off
Fast disk       (Apple) runs at full speed only while the disk is being read
Volume

Music and effects are separated by tracking which part of the game's code writes
each SID register (the music driver vs. the effect routines), so they can go to
different devices.


COMMAND LINE
------------
force7.exe [-c64 | -apple] [-clean | -original] [-sid | -adlib | -sb | -midi | -midifm]
           [-6581 | -8580] [-midiport=N] [-fullscreen | -window] [-scale=2..4]
           [-scanlines] [-norewind] [-pal | -ntsc]
-c64 / -apple start that version straight away. Command-line choices apply to that
session only; launcher changes are saved to force7.ini.


CONTROLS
--------
C64              Keyboard                       Controller (XInput)
Move             Arrows / numpad                Left stick / d-pad
Fire             Ctrl or Alt                    A / B
Crew menu        F1                             Back
Grenade          Space                          X
Music on/off     F7                             Y
Pause            End / Pause (RUN/STOP)         Start
Reset game       Shift+F7

Apple IIe        Keyboard                       Controller (XInput)
Move             Arrows / numpad                Left stick / d-pad (analogue)
Fire (button 0)  Ctrl                           A
Grenade (btn 1)  Alt                            B
Crew select      F1 (= both buttons)            Back (= both buttons)
Pause            End / Pause / Shift+Esc        Start
Resign (stats)   R
Sound on/off     Ctrl+T, sound mode Ctrl+S
Name entry etc.  type normally                  Y = Return, X = Space

Save state       F5                             LB
Load state       F8                             RB
Next save slot   F6 (slots 1-9)
Rewind (hold)    Backspace                      Left trigger
Fast forward     Tab (hold)                     Right trigger
Fullscreen       F11 or Alt+Enter
Menu / pause     Esc                            Right stick click

Save states live in "saves". The Apple disk is also written back there if the game
saves to it, so the original image in "data" is never modified.


END OF GAME (C64)
-----------------
Both C64 cracks lost the original loader, which also ended the game. As the C64
manual describes, the recomp now shows the Squadron Statistics panel when the
whole squad is lost or every plant level is cleared, and on Reset (Shift+F7):
surviving crew, score, completed levels, total humans and humans saved. Fire
starts a new game at the User's Name screen. The panel's layout follows the
Apple II version's (the C64 one is lost); the numbers come from the C64 game.

NOTES FOR THIS PREVIEW
----------------------
- In this preview the 6502 game code runs on a cycle-counted 6502 core inside the
  native runtime (native hardware layer, native KERNAL/Monitor, native audio). The
  static 6502 -> C translation of the unpacked game code is the next step.
- Apple: Ctrl+letter combinations reach the game as control codes.
- force7.log in the program folder records extraction, patches and anything
  unexpected (e.g. an unhandled ROM call) - useful for bug reports.
