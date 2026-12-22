# Ace Combat 3: Electrosphere — Windows PC Recomp

Targets: USA (SLUS-00972, 1 disc) and Japan (SLPS-02020/02021, 2 discs) in a single multi-launcher.
JP build gets English + language-pack support (Tahl model). Both builds get widescreen.

## 1. Disc layout (findings)

| File | USA | JP (both discs) | Notes |
|---|---|---|---|
| Boot EXE | SLUS_009.72 @0x80160000 | SLPS_020.20/.21 @0x80120000 (identical) | Loads main program, then BIOS Exec() |
| Main program | ACE.BIN, "PS-Y" packed → 0x80010000, 0xAC000 bytes, entry 0x8002539C | ACE3.BIN, plain PS-X EXE, 0x80010000, 0xAD000 bytes, entry 0x8002572C | |
| ACE.EXE | 0x80010000, 0x2E000 | — | Separate USA-only program (libgpu debug strings); purpose TBD |
| ACE.BPH/BPB | 127 entries, 31.8 MB | 574 entries, 94.9 MB (identical on both discs) | Data archive |
| ACE.SPH/SPB | 88 entries | 487 entries; disc 1/2 differ | XA audio + STR (MDEC) video |

JP disc 1 and disc 2 share all code and BPB data. Only SPB differs. SPH flag bit 0x80 means "on disc 1" and 0x40 means "on disc 2".
**The recomp can merge both discs into one virtual stream set, so no disc swap is needed.**

## 2. Formats (all implemented in tools/ and src/formats/)

- **BPH**: 16-byte header ("AC3E", ver 3, date, ?), u32 count, then pairs of (u32 size/4 | flags<<29, u32 sector offset).
- **BPB entry**: a nested container: u32 count, then u32 offsets relative to the container start. The first word is also an entry "type" (0x11 = mission package of 17 items).
- **ULZ** ("Ulz\x1A", Namco LZ, types 0/2): header u24 size|type, u24 literal offset|nbits, u24 copy offset. Flag words are read MSB-first (type 0 uses 31 bits). 1 = literal; 0 = u16 with dist=(v&mask)+1, len=(v>>nbits)+3. All 3,618 blobs decode cleanly. `src/formats/ulz.c` is our own implementation (ac3es-tools, GPL-3, was used only as a format reference).
- **PS-Y** (USA main exe): u8 nbits, then sentinel-terminated flag bytes (LSB first, 1 = literal), BE u16 (dist=v&mask or mask+1, len=v>>nbits or 1<<(16-nbits)). This mirrors SLUS @0x801641D0. `src/formats/psy.c` rebuilds a plain PS-X EXE.
- **SPH**: (u32 flags<<24 | xa_channel<<21 | sectors, u32 offset). Submode 0x64 = XA audio, 0x48 = STR video frames.

## 3. BPB map (JP)

| Entries | Content |
|---|---|
| 0–4 | Globals: effects TIMs, menu overlay (001, has save/menu strings), code overlays 002–004 |
| 5–65 | 61 mission packages (type 0x11) |
| 66–102 | 37 animation/map bundles (ULZ) |
| 103–111 | 24-bit stills |
| 112–125 | UI globals: fonts, menus, glossary, news headlines, intro monologue (104) |
| 126–185 | Mission briefing sets |
| 186–247 | Per-scene sets |
| 248–415 | Terrain tile sets |
| 416–573 | Aircraft encyclopedia |

**Code overlays** are BPB entries 1–5 (USA) and 1–4 (JP). They load into the heap, which starts after BSS: JP 0x800CC018 and USA 0x800CA908. Pointers inside them are pre-relocated, so their addresses are not fixed in the archive.
→ The recompiler keys overlay functions by (content hash, runtime load address), with an interpreter fallback for anything not pre-compiled.

## 4. Japanese text = pre-rendered images

- Japanese UI text is baked into 4bpp TIM textures. This includes the glossary, news headlines, menus, memory-card messages and the long intro monologue. Only Shift-JIS string found: the memory-card save title.
- About 3,700 textures exist only in the JP build, about 1,600 of them in the UI globals. A subset of those carries text (an estimate in the low thousands of strips).
- The in-mission radio has no JP text track (JP is voice-only; USA added English text in mission item 007/004).

**Language-pack design (Tahl-style table):**

| id | asset (BPB path + TIM hash) | rect (x,y,w,h in texture) | Japanese (original) | English | custom |
|---|---|---|---|---|---|

- The runtime hooks VRAM uploads (LoadImage). When a known text TIM is uploaded, each rect is re-rendered from the active language column with a bundled font. The result is uploaded at higher internal resolution, so English stays crisp and can use a smaller point size where it needs more room.
- The Japanese column is bootstrapped with tesseract `jpn` OCR, which gives a rough draft, and then hand-corrected.
- The editor shows the original image crop beside each row.
- Pack = a .tsv/.csv file plus an optional font file. The launcher offers Japanese / English / Custom.

## 5. Widescreen

- `SetGeomOffset(160,120)` is at JP 0x800A710C / USA 0x800A59BC. `SetGeomScreen` (H) is at JP 0x800A712C / USA 0x800A59DC.
- The game's dynamic FOV is at JP 0x80036634 (`H = (fov>>6)+300`). Other H writes are at 0x8008E350, 0x800985D8, 0x8009880C. The USA build has the same code at shifted addresses.
- GTE use (main exe): MVMVA 150, NCLIP 82, RTPS 41, RTPT 34.

Approach:
1. The HLE GTE scales projected X by 0.75 (16:9) around OFX.
2. A PGXP-style vertex cache tags GPU vertices that came from the GTE as 3D. Everything else is 2D HUD, which stays 4:3 and centred, with optional HUD-edge anchoring later.
3. Find and widen the game's screen-space culling checks (compares against 0..320) so objects don't pop at the new edges.
4. Render at native window resolution.

## 6. Architecture

- **recompiler**: MIPS R3000 → C for both main exes and all overlays (USA + JP). Shared runtime; per-version function tables.
- **runtime**: HLE BIOS/kernel, GTE, GPU → modern renderer (hi-res, widescreen, texture-replacement hook), SPU, CD-ROM reading the user's BIN/CUE, XA ADPCM, MDEC (STR), pad and memory card (saved to files).
- **launcher.exe**: pick USA or JP; for JP, pick a language (JP / EN / custom pack). Points at the user's disc folder and builds/caches the recompiled code on first run (same model as the other projects).

## 7. Voice subtitles (radio, voiced messages, narration)

Decisions (user): transcribe + translate all JP radio so it can be subtitled; launcher option to turn subtitles on;
translated text must match the original pixel style.

**Stream format (SPH type 5 = radio / voiced messages)**: `flags<<24 | channel<<19 | sector_count`.
The clip is the first `sector_count` XA sectors with that channel number from `offset` onward (channels share
interleaved slots; 1–31 per region). Other types: low 21 bits = sector span, stop at XA EOF.
`tools/xa` + `src/formats/xa.c` decode them; all 332 radio clips match their declared lengths exactly.

| SPH type | content | clips | length |
|---|---|---|---|
| 5 | radio chatter + voiced e-mails | 332 | 129 min |
| 9/10/11 | narration, in-game ads/news, intro monologue | 105 | ~11 min |
| 3 | FMV audio (STR) | 35 | ~12 min |
| 8 | music | 15 | ~17 min |

**Transcription**: pause-based segmentation (`tools/segment_asr.py`) → SenseVoice (sherpa-onnx, offline, from GitHub
releases) per cue → 1,833 cues (1,737 radio). Whisper-medium was tested: better on long lines but ~25 s/clip, so it is
kept as a spot-check tool only. The Japanese column is an ASR draft corrected during translation. `[?]` marks lines
to verify by ear.

**Table**: `lang/subtitles.tsv`: `id clip start end speaker japanese english custom kind` (same idea as the Tahl
table; the custom column overrides). Names follow the official USA spellings (`lang/glossary.tsv`). Speaker names:
only roles (HQ, Tanker) for now. Characters are assigned later by voice, not guessed.

**Runtime** (`src/runtime/subtitles.[ch]`): the CD-ROM HLE calls `subs_on_xa_start(lba, channel)` when the game starts an
XA stream. That is matched against the SPH clip table, and cues are timed from the decoded XA sample count (stays in sync
with pauses or slowdown). No game-code hooks are needed.

**Rendering**: the JP build's own Latin font (ACE.BPB 112/006: three sizes, full ASCII) is extracted from the user's disc at
build time (`tools/mkfont.py`). It is drawn at native 320×240-grid pixels with a 1 px drop shadow, centred at the bottom of the
16:9 frame, and integer-scaled. The same font renders translated text strips (section 4) so everything matches.

**Launcher options**: `Subtitles: Off / Radio & messages / All voice` (All adds narration, ads, intro),
`Subtitle language: follows text language (JP / EN / custom pack)`, `Speaker names: on/off`.

**Translation status**: complete first pass: **1,833 / 1,833 cues** (1,737 radio & voiced messages + 96 narration/ads).
109 cues carry `[?]` (ASR uncertain: verify by ear). The runtime hides the marker, and 5 cues that are only `[?]` are not shown.
Content covered: in-flight radio, voiced briefings & debriefings, all voiced e-mails (UPEO / General / Neucom / Ouroboros routes),
Electrosphere news broadcasts, talk shows, Ouroboros manifestos, ads, intro/cutscene voices.
Batches: `lang/work/batch01–10.tsv` (id, speaker guess, corrected JP, EN), merged by `tools/merge_batch.py`.
`tools/finalize_subs.py` normalizes for display: ASCII-only punctuation; display end ≥ 17 chars/s, min 1.2 s, capped at the next cue.
Fit: every cue wraps to ≤ 3 lines at 300 px (29 need 3 lines).

**Speakers (superseded, see Voice review below)**: only roles were shown (HQ, Tanker, Briefing, Debrief, News, Ouroboros, Ad, Host...). Character names are kept in
`lang/work/speaker_guesses.tsv` until confirmed by voice. Established from dialogue context: UPEO wingman = Erich, General ace /
Dision's partner = Keith, Night Raven pilot = Rena, "Fi" = Fiona, her sister Cynthia (Neucom), Simon = Neucom scientist.
JP-only names romanized: Nasimento (General executive), Claxon (UPEO representative, Gabriel W.).

**Font metrics**: `tools/mkfont.py` adds small kerning fixes for the 'text' style (`l` left bearing −1, `r` advance −1).
The runtime uses the same JSON.

**Voice review (2026-11-26)**
- `tools/speaker_id.py`: 3D-Speaker ERes2Net embeddings (sherpa-onnx, offline) for every radio cue ≥ 0.8 s.
  Anchors are passages where the dialogue names the speaker (`tools/speaker_id_anchors.py`): Rena "SARFで一緒だったレナです",
  Fi "フィーです", Cynthia "私はシンシア", Dision's video message, Keith "he was my partner", Park's press conference,
  Simon's interview, Claxon on TV. Held-out accuracy across the 9 characters: 94.5 %.
- `tools/speaker_final.py`: a name is shown only when (a) the line is an anchor; (b) it's a single-sender clip (≥ 3 lines, ≥ 75 % one voice,
  no two different speakers by context or strong voice); (c) voice agrees with the context guess; or (d) voice alone with margin ≥ 0.12
  and no conflicting guess. Lines that contain a speaker change ("—") stay unnamed.
  Result: **997 of 1,165** non-role radio lines named. Final list: `lang/work/speaker_final.tsv`.
- Voice corrected the context guesses in 42 lines. The UPEO notice e-mails and the "something's wrong with SARF" e-mail are Fi, not Rena.
  The SARF-disbanded / "join the revolution" broadcast (1394–1404) is **Park** (he defects to Ouroboros).
  The final "you were a program I created" speech (1311–1328) is **Simon**.
- `tools/recheck_flagged.py`: Whisper-medium second opinion on the flagged lines. 68 flags cleared, several corrected (e.g. 254 「成仏しやがれ」,
  1546/1785 「越え難い境界」, the name **Yoko** in 272/1320). **42 lines** remain flagged; most are music-heavy or crowd noise and need a human listener.
- Display: the speaker name is drawn in an accent colour (light blue) followed by ':' and then the line. Launcher option `Speaker names: on/off`.

## 8. Recompiler & runtime (2026-11-26): JP version boots to the title screen

**Pipeline** (`recomp/`)
- `discover.py`: recursive descent from the entry point, all `jal` targets, code pointers in data, `lui/addiu`-built pointers,
  frameless leaves after each `jr ra`, switch tables behind `jr`, plus `*_extra_roots.txt` fed back from the runtime.
  ACE3.BIN: **1,701 functions, 48 switch tables, 99.0 % of the text segment** (0x80025000–0x800B0200; data before and after).
- `recompile.py`: one C function per MIPS function. Branch targets become labels; delay slots are handled by capturing the condition before
  the slot. `jal` becomes a direct C call, `jr ra` becomes `return`, switch tables become C `switch`, and any other indirect jump goes through `psx_dispatch`.
  GTE/COP0/syscall/BIOS calls go to the runtime. `PSX_TICK` runs at function entry and on loop back-edges, which drives the scheduler and IRQs.
  The generated C compiles warning-free (~30 s). No unhandled instructions in reachable code.
- **Overlays**: code blobs in ACE.BPB are linked for fixed addresses at the heap base (JP 0x800CC018). Overlay 001 (title/menu)
  was verified in RAM at 0x800CC018 (99.9 % byte match) and recompiled: 194 functions. Overlays share the address range, so each
  overlay table carries probe words, and the runtime only uses it while those words are resident.
- The runtime logs any address it had to interpret to `missing_funcs.txt`; that feeds back into discovery. Power-on to title now runs with
  **0 interpreted entry points**.

**Runtime** (`src/runtime/`)
- `runtime.c`: RAM/scratchpad, EXE loader, dispatch (main + overlay tables, BIOS vectors, interpreter fallback), CPU helpers.
- `bios.c`: HLE of the 40 BIOS calls the game uses (heap, events, pads, memory-card stubs, SysEnqIntRP, HookEntryInt).
  The interrupt model follows PsyQ: libetc installs a `setjmp` hook. On an IRQ the runtime enters at the hook's `ra` with v0 = 1
  (the game's own setjmp layout: ra, sp, fp, s0–s7, gp), and ReturnFromException unwinds with `longjmp`.
- `hw.c`: IRQ controller, DMA (GPU linked list, CD, SPU, OTC), GPU command FIFO + VRAM, CD-ROM controller reading the user's
  BIN (libcd protocol, XA streaming feeds `subs_on_xa_start`), timers, SPU register file, 60 Hz VBlank, pad buffers.
  Post-BIOS-boot state matters: CD interrupt enable = 0x1F (the game never sets it itself).
- `gpu_soft.c`: reference software rasteriser (flat/Gouraud/textured polygons, sprites, CLUT 4/8/15-bit, semi-transparency,
  draw area/offset, VRAM copies). It is used for screenshots and as the accuracy reference for the PC renderer.
- `interp.c`: MIPS interpreter fallback.
- `boot_main.c` + `build/Makefile`: headless harness `ac3boot ACE3.BIN disc.bin [frames]` writes `shot_NNNNN.ppm` every 60 frames,
  `vram.ppm`, `ram.bin`, and a report (primitive counts, hot spots, IRQ/CD state).

**Status**: boots, reads the disc (ISO filesystem, archives, ULZ data), uploads textures, and renders the title screen
("Press START button") correctly in 320×480i. After ~19 s idle it starts the attract FMV (XA stream + MDEC). That shows as noise until
MDEC is implemented. `docs_img/recomp_title_jp.png` is the title as rendered by the recompiled code.

## 8b. Progress 2026-11-26 (phase 6): JP plays from boot to Mission 1 in-flight

- **MDEC** (`mdec.c`): RLE → dequant → IDCT → YUV→RGB, DMA0/DMA1; FMVs play (24-bit display mode in screenshots).
- **GTE** (`gte.c`): full command set with flags, UNR divide, register quirks; unit-tested. `gte_ws_scale` hook in RTPS/RTPT.
- **Pad**: the game drives SIO0 itself (libpad-style driver via `SysEnqIntRP` prio 2). Implemented interrupt chains
  (exception stack 0x8000F000, no IRQ nesting during chains), timer IRQs, delayed SIO ACK (~340 cycles) with time advancing
  on polling reads. Scripted input: `AC3_INPUT="frame=BTN+BTN;frame=;..."`.
- **Memory card**: HLE reports "no card"; the game offers to continue without saving (real card file = next step).
- **Path verified headless**: title → New Account → name entry → difficulty → (skip sound options) → save prompt → no-card
  continue → Data Swallow OS boot → EAPN news → mail (net phone) → Mission select → aircraft/weapon select → CONNECTED →
  Mission 1 "Awakening": terrain, sky, HUD, radar, radio portraits with Japanese text, ENGAGE, targets, mission timer.
- **Overlays**: heap overlays at 0x800CC018: 001 = title/account menus, 002 = Data Swallow (news/mail/briefing/hangar).
  Both compiled with probe tables (`jpo1_*`, `jpo2_*`). In-flight gameplay runs entirely in the main EXE; mission packages
  (BPB 006…) hold data only.
- **Discovery fixes**: jump tables are now resolved by a backward constant tracker (handles `lui/addiu` into saved registers,
  e.g. table base in `$s3` set in the prologue). Runtime misses that are really jump-table case labels are no longer turned into
  bogus functions (that split functions and caused a jump into garbage at 0x8013FC40).
- **Runtime logging**: every new interpreter entry is logged once (no 256-hit cap). `interp_dump_ring` prints the last 16
  control transfers on BREAK/illegal opcode. `AC3_DUMP_EVERY=N` writes `ram_NNNNN.bin` every N frames (for overlay ID).
- Remaining interpreted entries in the tested path: 3 (overlay 001 corner cases), fed back into `ovl1_extra.txt`.

## 8c. Progress 2026-11-27 (phase 7): saves, HD/widescreen renderer, sound, Windows build, USA, launcher

- **Memory card** (`card.c`): BIOS file-level HLE (open/read/write/lseek/close/firstfile/nextfile/delete/format,
  `_card_info/_card_load/_card_read/_card_write`) over standard 128 KB `.mcr` images in `saves/`. New account save and
  "Download" (load) verified; the file is a valid PS1 save (SC header, title).
- **HD / widescreen renderer** (`gpu_hd.c`): CPU rasterizer beside the native one (native VRAM stays authoritative for
  textures/readback). Targets bound to the display buffers (GP1 05); uploads/fills mirrored. Span rasterizer with
  plane-equation interpolation, 8.16 fixed UVs, affine like the PS1. `AC3_HD=K,aspect`.
  - 3D/2D split: PGXP-style. `gte_swc2_at` shadows SXY stores (address + value + precise float), and a value-keyed hash
    of every RTPS/RTPT output (`pgxp_hash`, epoch = frame) catches vertices copied via scratchpad/registers. A primitive
    is 3D when all its vertices match; 3D is un-squeezed with precise sub-pixel x/y, 2D stays 4:3 centred.
  - 2D backdrops: full-width polygons are stretched; untextured 2D polygons touching the screen edges are extended.
  - Game patches (recompiler `patches_<prefix>.txt`, C inserted after an instruction):
    - JP 0x8005fad0 / USA 0x8005e484: terrain/visibility footprint half-width (160*32767/H) widened by 1/ws.
    - JP 0x8003f6bc,0x8003f6ec / USA 0x8003f094,0x8003f0c0: HUD target records (+8 screen x) un-squeezed (`WS_X`).
  - Cost: ~15 ms per rendered game frame at 1280x720 on one slow core (game runs 30 fps). Threading is a later step.
- **Recompiler**: jump tables resolved by a backward constant tracker (`lui/addiu/ori/addu`, table base in saved regs);
  runtime misses that are jump-table case labels no longer become bogus functions; `gte_pc` recorded at each COP2 op.
- **SPU** (`spu.c`): 24 voices, ADPCM, ADSR (psx-spx rates), pitch modulation, noise, cubic interpolation, reverb,
  volume (15-bit x2), IRQ address; CD-XA decoded and resampled 37.8/18.9 kHz -> 44.1 kHz with prefill (no clicks), CD
  mute, CD volume. Output ring `spu_pull`; `AC3_WAV=file` records. Samples in `docs_audio/`.
- **Subtitles at runtime** (`subs_draw.c`): game font packed by `tools/font_from_disc.py` (stdlib; identical to
  mkfont+fontbin), clip registry `lang/clips_jp.tsv` (`tools/mkclips.py`), XA sample clock drives cue timing, start
  detection per channel run. Custom packs (`AC3_PACK`, TSV id/japanese/translation) override English by id;
  `lang/custom_pack_template.tsv` generated.
- **Windows build**: `src/platform/win32_main.c` (GDI present with aspect, XInput + keyboard, waveOut, 59.94 Hz pacing,
  Alt+Enter/F11 fullscreen, F2 disc swap with shell-open emulation, ac3.ini -> runtime settings, main program read from
  the disc via `iso.c`; USA ACE.BIN PS-Y unpacked at runtime). Launcher `src/launcher/launcher.c`.
  Wine does not run in this sandbox, so the Windows binaries are compile-tested only.
- **USA**: recompiled through the same pipeline (`us`, `uso1`, `uso2`; heap base 0x800CA908), roots seeded by
  `recomp/sigmap.py` (masked-signature mapping JP->USA, 1318/1704 functions). Boots, menus, prologue, Mission 1 in flight,
  widescreen verified.
- **build.py**: discs -> extract (main program, overlays, font) -> discover/recompile with shipped root lists -> MinGW ->
  dist/. Verified: generated C identical to the development builds for both versions; 1.5 min end to end.

## 8d. Progress 2026-11-28 (phase 8): English text images for the Japanese version

- **How the text is stored**: 4bpp (some 8bpp) TIMs, mostly **2-bit layers** (low bits / high bits, each shown through
  its own palette row). The game draws exact sub-rectangles: system-message sheets (several messages per line, some
  messages split around a gap where the game puts a digit, e.g. "ファイル _ にセーブします"), labels, mail/news/ad/briefing
  pages (12 lines x 20 px per layer, drawn as 200 px or 250 px strips, so each texture = 2 pages), and comm-window lines
  (10 px rows, 2 layers per mission texture).
- **Runtime** (`texrepl.c`): every completed VRAM upload is hashed (FNV-1a 64); a hit in the pack replaces the pixels.
  `AC3_TEXLOG` logs distinct uploads; `AC3_SAMPLOG` logs the rectangles + palettes the game samples from each live upload
  (hooked in `gpu_soft.c`), which defines the message rectangles.
- **Tools**: `texinv.py` (hash inventory, JP-only flag), `textslots.py`/`textcand.py`/`textview.py` (layer split, line
  pitch, candidate rects, annotated views), `bpbfs.py` (BPB + ULZ straight from the disc, pure Python), `textfont.py`
  (game font styles + derived 10 px `comm10`: global 3-row drop, 2-row descenders), `textpack.py` (renders the table:
  clears original glyph components whose centre is in the rect, keeps `=` rects, draws with the layer's own shades,
  squeezes long lines; writes `.act`).
- **Table**: `lang/text.tsv` (id, disc, path, mask, hash, rect, style, align, japanese, english). Batch 1 = everything met
  from boot to Mission 1: system sheets (235/236), labels, aircraft/weapon screens, disc messages, 10 pages, Mission 1
  comm lines: 219 rows / 37 textures, verified in game (menus, mail/news windows, hangar, comm window).
- **Subtitles yield to on-screen dialogue**: pack format ACT2 flags dialogue textures (pages `*/001|003/000.u.tim`, comm
  `*/015.u/001.tim`); when one of those replaced textures is drawn (checked in `tex_note_sample`), voice subtitles are
  hidden for 10 frames. Untranslated screens/missions and voice without text still get subtitles. Subtitles are always
  English (the Latin font has no kana) unless a custom pack is chosen, so "Japanese text + English subtitles" works.
- `build.py` renders `lang/text_en.act` from the user's disc. Custom packs: `mypack.tsv` (subtitles) + `mypack_text.act`
  (from `custom_text_template.tsv` via textpack.py); empty translations fall back to English.
- **Batch 2 — all radio comm lines** (`lang/comm/NNN.txt`, one file per comm texture 005–065, merged by
  `tools/commrows.py`): every mission and all four branches (UPEO, General/Keith, Dision/Ouroboros, Neucom/Fiona), about
  1,030 lines. Lines are kept within the 180 px sampled width (a few squeezed to >= 0.96); duplicate textures (024/059/
  064/065, 053/054 ending) share text. Table now 1,244 rows / 97 textures; `custom_text_template.tsv` regenerated.
  Rendering checked offline (previews); in-game check so far covers Mission 1 only.
- **Batch 3 — all mail, news, briefing and story-caption pages** (`lang/pages/<dir>_<001|003>.txt`, 177 textures,
  ~2,350 lines, merged by `tools/pagerows.py`; reading sheets from `tools/pagesheet.py`). Width 250 for briefings (003),
  200 for mail/news (001), widened to the Japanese ink where it is wider (white-on-black story captions use 256);
  per-layer background detection handles the inverted/gray pages. Aircraft names follow the USA disc (Su-43 Berkut,
  R-211 Orcinus, XFA-36A Game, R-531 Mobura, R-311 Remora, RF-12A2 Blackbird, F-15S/MT Eagle+, F-16XA Sakerfalcon);
  `lang/glossary.tsv` updated (Antlion, not Antorion). Table: 3,598 rows / 274 textures; 111 lines squeezed, all >= 0.89.
  Checked offline (previews); not yet seen in game past Mission 1.
- **Batch 4 — everything else with Japanese text** (triage of all 1,738 remaining JP-only textures with
  `tools/texty.py` (text-likeness score) and `tools/texsheet.py` (contact sheets); most turned out to be graphics or
  English already). Added:
  - debriefing results `*/004|005/000.u.tim` and mail/news continuation pages `*/001/00[123].u.tim` (lang/pages,
    full-path file names, `tools/pagerows.py`);
  - the Data Swallow encyclopedia: 62 entries `186–247/000.u/00[01].tim` (144x198 or 256x256, 18 px lines, two layers)
    plus five 144-wide news panels `*/001/000.u.tim` — English prose in `lang/ency/*.txt`, word-wrapped into the slots
    by `tools/encyrows.py`; its keyword list `121/000/*.u.tim`;
  - labels via `tools/labelrows.py` (`lang/labels/*.txt`, one row per texture or `NNN.i` lines): 150 mail/news
    subjects `122/000`, encyclopedia keywords, scene titles `125/000`, options/screen-setup labels `115/004.u`;
  - the 24-bit news still `103/000/000.tim` (textpack now renders 24-bit TIMs directly).
  - textpack: `~` = clear the Japanese and draw nothing (spare lines).
  Table: 5,184 rows / 647 textures; 129 lines squeezed, all but one >= 0.89. Checked offline (previews) only.
- **Names** confirmed by the encyclopedia: Neo United Nations (NUN), Fiona Chris / Cynthia Bridgitte Fitzgerald,
  Aldair Carlos Nascimento, Simon Orestes Cohen, Yoko Martha Inoue, Peek-a-boom, Peyton conflict (glossary updated).
- **Scope left**: no known Japanese text textures remain; the "Data Swallow boot line" from earlier notes was not
  found among the JP-only textures (the boot screens are English) and may have been the plug-in line already done.
  A play-through check for anything the triage missed is still worthwhile.

## 9. Next steps

1. **In-game check of all translated text** (everything was verified offline only past Mission 1). (offline from the inventory:
   fixed layouts), the 24-bit news page (103/000/000), the Data Swallow boot line, logo texts.
2. Real-hardware test of the Windows builds (Wine is unavailable here); renderer threading (bands) and an optional GPU path.
3. Analog stick (DualShock mode) and controller rebinding UI in the launcher.
4. Overlays 003–004 (identify when they load) and the remaining interpreter entries from longer play-throughs
   (`missing_funcs.txt` -> `recomp/*_extra*.txt`, `recomp/feedback_us.sh`).
5. Disc 2 auto-swap detection (currently F2), subtitle placement per screen.
6. Optional human listening pass for the 42 `[?]` subtitle lines.

## Windows release: build from the roms folder (no Python on the player's PC)
- `src/builder/gen_core.c`: C port of discover.py, recompile.py, font_from_disc.py, textpack.py (+ ISO/cue reader, BPB/ULZ,
  PS-Y unpacker). Verified byte-identical to the Python tools: generated C for JP and USA (main + both overlays),
  hudfont.fnt, text_en.act and the custom-template fallback pack. CLI: `src/builder/gen_cli.c` (`ac3gen`).
  Discovery pushes calls/tails in sorted order (Python used set order); only the unused 'tails' field differed.
- Launcher scans `roms\` (2 levels) for .cue/.bin/.img, identifies discs by SYSTEM.CNF (SLPS_020.20/.21, SLUS_009.72) and
  main-program FNV hash; on Play builds when the exe is missing or `cache\<ver>\stamp.txt` != BUILD_ID + disc fingerprint:
  recompile -> font + text pack (JP) -> parallel compile with `compiler\zig\zig.exe cc -target x86_64-windows-gnu`
  (falls back to zig/gcc on PATH) -> link -> move into place. Log: `cache\build.log`. Custom packs: `x_text.tsv` -> `x_text.act`.
- Bundled compiler: zig 0.17.1 from the PyPI `ziglang` win_amd64 wheel, lib trimmed to mingw + any-windows-any headers
  (tested trimmed on Linux with a fresh cache: USA game cross-built in 93 s). clang-built harness RAM == gcc-built
  harness RAM at frames 600-2400 (JP, scripted input).
- `tools/make_release.sh <zig-win dir> <out>` -> AC3Recomp_win64.zip (~75 MB, 311 MB unpacked); checks no game code ships.
- Not run on real Windows yet (Wine is broken in this sandbox): launcher + build orchestration are compile-tested only.

## 8h. Progress 2026-11-29 (phase 13): renderer performance

Report: 3x 16:9 had unplayable slowdown on Windows.
- Causes: (1) the HD rasterizer ran on the game thread, one core; (2) every VBlank (60/s) the frame was converted
  twice (RGB555 -> RGB888 -> BGRA) and stretched with GDI `HALFTONE`, which is very slow for HD frames at
  non-integer window sizes (e.g. 720p in a 1080p fullscreen window).
- `gpu_hd.c`: primitives are resolved at submission (vertex lookup/widescreen mapping, clip, texture state) into a
  command queue; a thread pool (`AC3_THREADS`, default = cores up to 8; Win32 SRW/condvars or pthreads) rasterizes
  it, each thread owning interleaved 8-row stripes, so per-row order is unchanged. Flush points: before VRAM
  uploads/fills/copies (`gpu_hd_sync`, `gpu_hd_pre` in `hw.c`), native draws not confined to a display buffer,
  textures sampled from a display buffer (immediate), present, display change. ~4 flushes per VBlank in flight.
  VRAM mirroring and presentation run on the pool too.
- Inner loops: per-mode textured loops, table flat shading, per-column rect texel tables. Output verified
  byte-identical to the previous renderer on all 103 HD screenshots of the JP flight script, with 1, 2 and 5 threads.
- Harness, JP 6200 frames, 2 slow cores: HD cost 39 s -> 13 s (old 49.6 s total, new 23.2 s; no-HD 10.6 s).
- `win32_main.c`: `hw_present_frame32` (0x00RRGGBB straight from the renderer, LUT conversion, subtitles drawn in
  place: `subs_px_bytes`), OpenGL 1.1 presenter (texture + letterboxed quad, linear filter, swap interval 0, refuses
  the software "GDI Generic" GL), GDI fallback uses COLORONCOLOR. ini `[video] threads / present=gdi / smooth /
  show_perf`; F3 = fps + ms of work per frame in the title. Links `-lopengl32`.
- Runtime scale cap raised to 9 (launcher offers 9x). Launcher `BUILD_ID` -> `ac3-build-2` so existing installs rebuild.
- Windows builds compile-tested only (zig and MinGW); release flow re-run from the release folder (JP game built in 97 s).

## 8i. Progress 2026-11-29 (phase 13b): 4x feedback

User at 4x 16:9 (8 threads): ~45 fps, 22 ms work/frame, on the 640x480 OC menu.
- 480-line screens were scaled by K like 240-line ones: 3413x1920 at 4x (6.5 Mpx, 26 MB uploaded per VBlank).
  Targets now carry their own scale `k = kscale(h)` (K for <=256 lines, round(K*240/h) otherwise): 1706x960 at 4x.
  Subtitles are always drawn in 320x240 logical space (sk = oh/240), which also fixes their size/position on
  480-line screens. Mode-change frame (target height != display height) falls back to the native picture.
- Presentation moved to its own thread: 3-slot mailbox (`post_frame` fills a free slot via
  `hw_present_frame32_to`, presenter shows the newest), OpenGL context lives on the presenter thread, vsync on
  by default (`[video] vsync`). Upload/scaling/vsync no longer count against the game thread.
- VRAM mirror uses a per-column table. `hd_draw_ms` accumulates draw/mirror/convert time; F3 shows game vs
  drawing ms and frames shown per second with presenter ms per frame.
- 240-line output still byte-identical to phase 13a. Harness, 2 threads, 6200 frames: drawing 9.3 s at 3x,
  11.1 s at 4x. BUILD_ID -> ac3-build-3.
- Phase 13c: user got a black screen (60 fps, presenter 0.1 ms/frame). The slots start empty and
  `gpu_hd_present32_to(dst=NULL, cap=0)` fell into the internal-buffer path, returning 1 while the slot stayed
  NULL. Internal buffer now only with cap=(size_t)-1; NULL/too small returns -1 so the caller allocates.
  `tests/slottest.c` (link into the harness, AC3_SLOTTEST=1) runs post_frame's slot logic every VBlank and
  compares each slot with the renderer's output: 6200 HD + 1500 native frames, 0 bad. BUILD_ID -> ac3-build-4.
- Phase 13d (user: 4x fine; 9x mostly fine, menu dips to 50, "ground distortion"):
  - Distortion = 3D polygons classified 2D (squeezed toward the centre): pieces the game clips/subdivides on the CPU
    (near-plane clipped terrain in flight, cached vertex grids in the briefing map, tunnel menu) keep most GTE
    vertices but get one or two CPU-made ones, and the rule required every vertex to hit the hash. Found with a
    write-watch build (MW* macro hook printing `__func__`; writer jpo2_800ff9ac copies RTPT outputs into packets) and
    a scripted dive (`flight_input` + `6200=UP+SQUARE;6500=SQUARE`). New rule: 3D if hits >= 2 and hits >= nv-1, or
    hits >= 2 on a texture (page+CLUT key) used by 3D polygons in the last 2 frames. AC3_HD_STRICT3D=1 = old rule.
    Over a 7200-frame run 47 frames change: all removals of displaced wedges/slivers; HUD, radar, text unchanged.
  - Harness: AC3_SHOT_FROM / AC3_SHOT_EVERY for per-frame screenshots.
  - Presenter: frames >= 2x the window are box-averaged n x n on the presenter thread (`[video] supersample`).
  - BUILD_ID -> ac3-build-5.
- Phase 13e (user: "slight distortion" in the aircraft select menu, 4x 16:9):
  - F4 / AC3_HD_SHOW2D=1 debug view (2D-classified polygons red, 3D blue): the tunnel is fully 3D; only the
    floating capsule particles are 2D. The stepped tunnel edge is the original look (same in 4:3).
  - The visible bending was PS1 affine texture mapping on large near polygons, magnified at 4x. GTE now keeps
    view depth per projected vertex (`pf_z` -> `pgxp_t.z` / `pgxp_hash_t.z`, m3/4096); 3D polygons whose vertices
    all have depth, with depth varying >2%, are textured perspective-correct (u/z, v/z, 1/z planes, per-pixel
    divide). AC3_HD_PERSP=0 / `[video] perspective=0` = original affine. Perspective-off output byte-identical to
    phase 13d (75 frames). Cost: drawing +25% (13.1 s -> 16.4 s, 6400 frames 4x on 2 cores).
  - BUILD_ID -> ac3-build-6.

## 9. Model format, viewer and exporter (phase 14)

- Found with a tracking build: debug header where MR32 records its address in a ring and `gte_op` logs the reads
  before each RTPS/RTPT per generated function (`__func__`); plus an MW* write watch. Aircraft select screen: the
  main program's 0x80062cf8 projects vertex blocks; 0x80062e8c (GT3) and 0x80062fec (GT4) build the packets.
  The bytes were then found in the archive (`117/001/000/001.u`), loaded unchanged with offsets relocated.
- **Model file**: +0 flags, +4/+8/+12 vertex blocks (quarter, half, full scale; or all the same offset = 1 block),
  +16 0 (self), +20 triangle list, +24 quad list. Vertex block: u32 n, then 20 bytes per 3 vertices
  (xy0 xy1 xy2 as s16 pairs, z0|z1<<16, z2). Triangle record 32 bytes: u32 ?, idx[3]+pad, rgb0|code, rgb1, rgb2,
  uv0|clut, uv1|tpage, uv2. Quad record 36 bytes: u32 ?, idx[4], rgb0|code, rgb1, rgb2, rgb3, uv0|clut,
  uv1|tpage, uv2|uv3<<16. Indices are bytes (<= 256 vertices). Faces are single-sided (NCLIP > 0 in y-down screen space; quads also
  accept NCLIP(v3,v1,v2) < 0). Models point their nose at +z.
- Colours are static (baked shading) and copied straight into the packets; modulation is col/128.
- **Textures**: the TIMs packed next to a model carry their VRAM positions, which match the polygons' tpage/CLUT.
  The tools rebuild VRAM per model: entry 0's TIMs first, then the model's own BPB entry, farthest path first so the
  TIMs closest to the model win.
- Mission packages keep aircraft as groups: 3-block high-detail model, single-block medium, (non-model item),
  single-block low. The flight object list (56-byte entries: +12 vertex block, +16 model header, +20 matrix,
  +52 callback) and LOD choice are built by 0x800675b8.
- Counts: JP disc 1 921 unique models (1346 occurrences); all three discs 1169. USA archive: overlays 1-5,
  mission packages 6-45, hangar aircraft 47-68 (one each).
- `src/modelviewer/ac3model.c` (catalog, decode, VRAM/TIM, PNG with deflate, GLB writer, software preview),
  `modeltool.c` (CLI), `viewer_win32.c` (AC3ModelViewer.exe, Win32 + OpenGL 1.1). GLB: axes (-x, -y, z) so nose +Z, up +Y; triangles written (0,2,1)/(1,2,3) so they are counter-clockwise; 1/16 m per unit; textures cropped to the used texels; KHR_materials_unlit; vertex colours = min(1, col/128).
  All 921 disc-1 exports pass the Khronos glTF validator with 0 errors / 0 warnings; an independent Python GLB
  reader renders them the same as the tool's preview. The Windows viewer is compile-tested only (no Wine here).
- Not yet: terrain tiles (drawn by 0x8008db20, own format), the in-game part hierarchy (not needed so far: each
  aircraft is a single mesh per LOD), names for models.
- Phase 14b (user: "transparent sides" in the viewer): the first build had the winding reversed, so culling kept
  the inside faces (a closed mesh still looked solid in the preview, which hid it). Checked with face normals vs the
  model centre (median 73% outward after the fix; thin parts make 100% impossible), and front/back/side/top renders.
  Because of that the first nose-direction check was wrong too; the mapping is now (-x, -y, z).

## 10. Phase 14c: widescreen spikes/wedges on the aircraft select screen

User: wingtip/exhaust distortion on the rotating aircraft in the weapon/aircraft select menu (16:9 only).
- Present with perspective on and off, absent in 4:3, absent in the game's own (squeezed) native picture: a renderer
  problem. (Careful: harness runs must use a fresh folder, a saves/ dir from an earlier run changes the game path.)
- Cause: the vertex hash is keyed by the packed screen value only. In this menu two projection centres are in use
  (aircraft panel OFX=80, background OFX=160); an aircraft vertex could match a background vertex with the same
  integer position, whose precise (un-squeezed) X belongs to the other centre: off by up to ~30 native pixels. The
  same mix-up fed wrong depths to perspective texturing (swirled ground patches in low flight).
- Fix: the GTE records the projection centre (OFX) with every precise vertex (`pgxp_t.cx`, `pgxp_hash_t.cx`).
  A polygon's centre is the one most of its vertices agree on (address tags weigh 3, hash hits 1); hash hits with
  another centre are ignored, and untagged vertices are un-squeezed around the polygon's centre (not the screen
  centre). 48 consecutive frames of the rotating aircraft clean; full 7200-frame script: 5 of 120 screenshots change,
  all fixes (wingtip strip, exhaust spike, swirled terrain, a briefing icon).
- Tried and dropped: re-checking facing with precise coordinates (no effect).
- BUILD_ID -> ac3-build-7.

## 11. Music: format and the Sound Room player (phase 15)

**Where the music is.** All of AC3's music is CD-XA ADPCM in ACE.SPB, indexed by ACE.SPH. Nothing is sequenced:
the SPU only holds sound effects. Two sample banks are uploaded by manual SPU port writes (not DMA): a global bank
from BPB 000/004 (SPU 0x1010..~0x4B000; header of 20-byte instrument records: u32 group, u16 pitch x2, root key,
key range, u32 ADSR, u32 SPU address) and a per-mission bank in item 016 of each mission package (SPU 0x50090..).
- SPH entry = u32 (flags<<24 | ch<<21 | sectors), u32 sector offset into SPB. `flags & 15` = type; flags 0x80 / 0x40 =
  present on Japan disc 1 / disc 2 (USA: both set).
- **Type 3 = in-mission music.** Long regions interleave 7 music channels: XA channel byte = SPH ch * 4 (4, 8 .. 28),
  37.8 kHz stereo (a few 18.9 kHz), plus 18.9 kHz mono voice channels 1-3 and some video. Each channel carries songs
  back to back; a song runs from its SPH offset to the next type-3 entry on the same channel (verified: silence
  sits right at those boundaries; songs are 1-4 minutes). The SPH sector field of a type-3 entry is NOT the song
  length (it is ~15-25 s; the game reads far past it). The last song on each channel ends where the channel stops.
- **Type 8 = movies**: STR video with the soundtrack on XA channel 0; the sector field is the movie length.
- Types 5 (radio), 9/10/11 (narration/voice), 4 (misc) are not music.
- Counts: Japan 35 music (27 disc 1 + 8 disc-2-only) + 15 movies; USA 39 music + 4 movies with channel-0 audio.
  With both versions loaded, 34 USA songs are identical to Japan ones (fingerprint of the first audio sectors).

**Player** (`src/musicplayer/`): `ac3music.c` (catalog, decode via `src/formats/xa.c`, trim, WAV, TIM loader),
`flac_enc.c` (own encoder: fixed predictors 0-4, Rice partitions, L/S R/S M/S, MD5, Vorbis comments; every export
passes `flac -t` and decodes bit-identical to the WAV), `ui.c` (480x300 software UI; headless `ac3musictool shot`),
`player_win32.c` (waveOut thread, worker threads for decode/export, integer-scaled window).
Art from the disc: HUD atlas BPB 0/3/1 (in-flight HUD font, 8x8 cells at x=128, y=71+8k for 0x20..0x5F), title
font 0/3/2 (red, outlined; JP rows ABCDEFGHIJ / KLMNOPQRS / TUVWXYZ.!? / 0123456789; USA has KLMNOPQRS- and no
digits, so the player draws menu-font digits in its colours), menu font JP 112/6 'text' set (y0 192, pitch 16,
rows from 0x21/0x41/0x61) or USA 0/3/5 (pitch 20, rows from 0x20/0x40/0x61, ink starts 2 px down).
Not verifiable here: Wine in this sandbox aborts on start, so the Win32 shell is untested at runtime.
