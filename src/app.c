#include "app.h"
#include "platform.h"
#include "c64.h"
#include "apple2.h"
#include "media.h"
#include "unzip.h"
#include "sndroute.h"
#include "rewind.h"
#include "sidecar.h"
#include "font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#define APP_VERSION "v1.0.1"
#define AUDIO_RATE 44100
#define UI_W 640
#define UI_H 400
#define MAX_VERSIONS 16

/* ---------------- known releases ---------------- */
typedef struct {
    int platform;          /* 0 C64, 1 Apple */
    uint32_t crc;
    const char *label;
    int playable;
    uint16_t skip_from, skip_to;      /* crack intro skip */
    uint16_t entry;                   /* game entry (C64: after decrunch) */
    uint16_t music_lo, music_hi, sfx_lo, sfx_hi;
    const char *note;
    uint16_t name_addr;               /* C64: 20-char user name slot the original loader filled in */
    uint16_t skip2_from, skip2_to;    /* second crack-menu skip */
    int fp_game;                      /* C64 game image of the Silicon Force / Future Projects lineage:
                                         end-of-game panel + cheat addresses are known */
} known_release;

static const known_release KNOWN[] = {
    {0, 0x4776b7b4, "C64 - Future Projects crack (PAL)", 1, 0x122a, 0x1296, 0x1786, 0x1900, 0x1c00, 0x3000, 0x3400, "crack intro can be skipped", 0x0c24, 0, 0, 1},
    {0, 0x10af3156, "C64 - D64 release (Silicon Force / FP)", 1, 0x0597, 0x05d7, 0x1786, 0x1900, 0x1c00, 0x3000, 0x3400, "same game as the T64; crack intro + menu can be skipped", 0x0c24, 0x88a2, 0x88ae, 1},
    {0, 0x043155ea, "C64 - D64 trainer edition (+6, manual, loader)", 1, 0, 0, 0, 0, 0, 0, 0, "own menus: manual reader (RUN/STOP), Y/N cheats, Datasoft name screen", 0, 0, 0, 0},
    {1, 0xa646e5ca, "Apple IIe - Coast to Coast crack", 1, 0x0a1d, 0x0a20, 0, 0, 0, 0, 0, "crack screen can be skipped"},
    {1, 0x01d48369, "Apple IIe - original (WOZ, uncracked)", 1, 0, 0, 0, 0, 0, 0, 0, "bit-level original: real copy protection, no crack"},
    {1, 0x6c69295b, "Apple IIe - original .dsk dump (incomplete)", 0, 0, 0, 0, 0, 0, 0, 0, "protected data missing from this .dsk: use the WOZ original instead"},
};

typedef struct {
    int platform;
    uint32_t crc;
    char label[96];
    char src[260];
    char data_path[300];
    const known_release *known;
    char pic_path[300];        /* C64 title picture program from the same release, if any */
    int playable;
} found_version;

/* ---------------- options ---------------- */
typedef struct {
    int version_idx;       /* index into found list */
    int skip_crack;
    int preset;
    int music_dev, sfx_dev;
    int a2_sound;          /* 0 speaker, 1 FM, 2 MIDI, 3 C64 SID (needs a C64 version) */
    int sid8580;
    int midi_port;
    int scale;
    int fullscreen;
    int scanlines;
    int a2_monitor;        /* 0 colour 1 green 2 white */
    int rewind;
    int fast_disk;
    int c64_intro;         /* show the release's title picture before the game */
    int cheats;            /* C64 cheat preset (0 off) */
    int volume;            /* 0..10 */
    int c64_ntsc;
    char last_crc[16];
} options;

static const char *PRESET_NAMES[] = {"Original SID", "AdLib (FM music + FM effects)", "Sound Blaster (FM music + digital effects)",
                                     "General MIDI music + SID effects", "General MIDI music + FM effects", "Custom"};
static const int PRESET_DEV[5][2] = {{DEV_ORIGINAL, DEV_ORIGINAL}, {DEV_FM, DEV_FM}, {DEV_FM, DEV_DIGI}, {DEV_MIDI, DEV_ORIGINAL}, {DEV_MIDI, DEV_FM}};

/* ---------------- app state ---------------- */
enum { MODE_LAUNCHER, MODE_GAME, MODE_BOOTING, MODE_INTRO, MODE_STATS, MODE_MANUAL };

static struct {
    char base[260];
    options opt;
    options ini;              /* what gets written to force7.ini (command-line overrides are not persisted) */
    found_version ver[MAX_VERSIONS]; int n_ver;
    int mode;
    int running_platform;       /* -1 none */
    int running_idx;
    c64 *c;
    c64 *intro;                 /* title picture machine (runs while the game unpacks) */
    sidecar side;               /* C64 sound for the Apple version */
    int side_live;              /* C64 sound takes over once the game itself starts making sound */
    int intro_frames, intro_boot_done;
    int intro_stage;            /* 0 copyright 1 credits 2 story + name 3 title picture */
    char player_name[21]; int name_len;
    uint16_t name_addr;
    int game_entered;           /* C64: game entry point reached this session */
    int entry_frames;
    int end_timer;              /* frames the end-of-game condition has held */
    struct { int alive_mask, completed, saved, total; char score[7]; } stats;
    int humans_initial[6]; int humans_captured;
    uint32_t stats_bg[C64_FB_W * C64_FB_H];
    int restart_to_name;
    char *manual; int manual_lines, manual_top; char **manual_line;
    apple2 *a;
    sndroute snd;
    rewind_buf rw;
    uint8_t *state_tmp;
    uint64_t last_sid_cycle;
    uint32_t ui[UI_W * UI_H];
    uint32_t *out; int out_w, out_h; float out_aspect;
    float audio[8192]; int audio_n;
    int menu_sel;
    int keys[AK_COUNT];
    app_pad pad, pad_prev;
    int quit;
    int slot;
    char toast[96]; int toast_frames;
    int rewinding, fast_forward;
    int booting_frames;
    int midi_open_port;
    uint8_t a2_typed[64]; int a2_typed_n;
    int boot_stage_logged;
    FILE *logf;
} A;

static void app_log(const char *s) {
    if (!A.logf) { char p[300]; snprintf(p, sizeof p, "%s/force7.log", A.base); A.logf = fopen(p, "w"); }
    if (A.logf) { fprintf(A.logf, "%s\n", s); fflush(A.logf); }
}
static void toast(const char *s) { snprintf(A.toast, sizeof A.toast, "%s", s); A.toast_frames = 150; app_log(s); }

/* ---------------- file helpers ---------------- */
static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 64 * 1024 * 1024) { fclose(f); return NULL; }
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f); *len = (size_t)n; return b;
}
static int write_file(const char *path, const void *d, size_t n) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    size_t w = fwrite(d, 1, n, f); fclose(f); return w == n ? 0 : -1;
}
static const char *ext_of(const char *p) { const char *d = strrchr(p, '.'); return d ? d + 1 : ""; }
static int ieq(const char *a, const char *b) { while (*a && *b) { if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0; a++; b++; } return *a == *b; }

/* ---------------- settings ---------------- */
static void opt_defaults(options *o) {
    memset(o, 0, sizeof *o);
    o->skip_crack = 1; o->preset = 0; o->music_dev = DEV_ORIGINAL; o->sfx_dev = DEV_ORIGINAL;
    o->scale = 3; o->rewind = 1; o->fast_disk = 1; o->volume = 8; o->midi_port = 0; o->c64_intro = 1;
}
static void opt_load(void) {
    char p[300]; snprintf(p, sizeof p, "%s/force7.ini", A.base);
    FILE *f = fopen(p, "r"); if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char k[64], v[128];
        if (sscanf(line, "%63[^=]=%127s", k, v) != 2) continue;
        int iv = atoi(v);
        options *o = &A.opt;
        if (!strcmp(k, "skip_crack")) o->skip_crack = iv;
        else if (!strcmp(k, "preset")) o->preset = iv;
        else if (!strcmp(k, "music_dev")) o->music_dev = iv;
        else if (!strcmp(k, "sfx_dev")) o->sfx_dev = iv;
        else if (!strcmp(k, "apple_sound")) o->a2_sound = iv;
        else if (!strcmp(k, "sid8580")) o->sid8580 = iv;
        else if (!strcmp(k, "midi_port")) o->midi_port = iv;
        else if (!strcmp(k, "scale")) o->scale = iv;
        else if (!strcmp(k, "fullscreen")) o->fullscreen = iv;
        else if (!strcmp(k, "scanlines")) o->scanlines = iv;
        else if (!strcmp(k, "apple_monitor")) o->a2_monitor = iv;
        else if (!strcmp(k, "rewind")) o->rewind = iv;
        else if (!strcmp(k, "fast_disk")) o->fast_disk = iv;
        else if (!strcmp(k, "volume")) o->volume = iv;
        else if (!strcmp(k, "c64_ntsc")) o->c64_ntsc = iv;
        else if (!strcmp(k, "c64_intro")) o->c64_intro = iv;
        else if (!strcmp(k, "c64_cheats")) o->cheats = iv;
        else if (!strcmp(k, "last_version")) snprintf(o->last_crc, sizeof o->last_crc, "%s", v);
    }
    fclose(f);
}
static void opt_save(void) {
    char p[300]; snprintf(p, sizeof p, "%s/force7.ini", A.base);
    FILE *f = fopen(p, "w"); if (!f) return;
    A.ini.version_idx = A.opt.version_idx;
    options *o = &A.ini;
    fprintf(f, "# Force 7 recomp settings (also settable from the launcher or the command line)\n");
    fprintf(f, "skip_crack=%d\npreset=%d\nmusic_dev=%d\nsfx_dev=%d\napple_sound=%d\nsid8580=%d\nmidi_port=%d\nscale=%d\nfullscreen=%d\nscanlines=%d\napple_monitor=%d\nrewind=%d\nfast_disk=%d\nvolume=%d\nc64_ntsc=%d\n",
            o->skip_crack, o->preset, o->music_dev, o->sfx_dev, o->a2_sound, o->sid8580, o->midi_port, o->scale, o->fullscreen, o->scanlines, o->a2_monitor, o->rewind, o->fast_disk, o->volume, o->c64_ntsc);
    fprintf(f, "c64_intro=%d\nc64_cheats=%d\n", o->c64_intro, o->cheats);
    if (A.opt.version_idx >= 0 && A.opt.version_idx < A.n_ver) fprintf(f, "last_version=%08x\n", A.ver[A.opt.version_idx].crc);
    fclose(f);
}

/* ---------------- media scan / extraction ---------------- */
static void add_version(int platform, uint32_t crc, const char *src, const uint8_t *data, size_t len) {
    for (int i = 0; i < A.n_ver; i++) if (A.ver[i].crc == crc && A.ver[i].platform == platform) return;
    if (A.n_ver >= MAX_VERSIONS) return;
    found_version *v = &A.ver[A.n_ver];
    memset(v, 0, sizeof *v);
    v->platform = platform; v->crc = crc;
    snprintf(v->src, sizeof v->src, "%s", src);
    v->known = NULL;
    for (size_t k = 0; k < sizeof KNOWN / sizeof KNOWN[0]; k++) if (KNOWN[k].crc == crc && KNOWN[k].platform == platform) v->known = &KNOWN[k];
    if (v->known) { snprintf(v->label, sizeof v->label, "%s", v->known->label); v->playable = v->known->playable; }
    else { snprintf(v->label, sizeof v->label, "%s - unrecognised release (CRC %08X)", platform ? "Apple IIe" : "C64", crc); v->playable = 1; }
    snprintf(v->data_path, sizeof v->data_path, "%s/data/%s_%08x.%s", A.base, platform ? "apple2" : "c64", crc,
             platform ? ((len > 4 && !memcmp(data, "WOZ", 3)) ? "woz" : "dsk") : "prg");
    write_file(v->data_path, data, len);
    if (!platform) {
        snprintf(v->pic_path, sizeof v->pic_path, "%s/data/c64_%08x_pic.prg", A.base, crc);
    }
    char msg[400]; snprintf(msg, sizeof msg, "extracted %s from %s", v->label, src); app_log(msg);
    A.n_ver++;
}

static void extract_manual(const uint8_t *prg, size_t len) {
    char out[300]; snprintf(out, sizeof out, "%s/data/c64_manual.txt", A.base);
    FILE *chk = fopen(out, "rb"); if (chk) { fclose(chk); return; }
    c64 *t = (c64 *)calloc(1, sizeof(c64));
    c64_init(t, 0, AUDIO_RATE);
    int e = c64_load_prg(t, prg, (int)len, 1, 0);
    c64_file pf; memset(&pf, 0, sizeof pf); pf.load = 0x0801; pf.data = (uint8_t *)prg + 2; pf.len = (int)len - 2;
    c64_start_basic_sys(t, (uint16_t)media_c64_sys_addr(&pf), (uint16_t)e);
    for (int i = 0; i < 250; i++) { t->sid.out_len = 0; c64_run_frame(t); }
    /* text: screen codes (mixed-case set), $00 = line break; ends at a long run of breaks */
    const uint8_t *m = t->ram + 0x8a61;
    if (!(m[16] == 0x46 && m[17] == 0x0f)) { free(t); return; } /* "Fo" of "Force 7" */
    char *txt = (char *)malloc(16384); int k = 0, zeros = 0, tildes = 0;
    for (int i = 0; 0x8a61 + i < 0xb000 && k < 16000; i++) {
        uint8_t x = m[i] & 0x7f;
        if (x == 0) {
            if (tildes) { for (int r = 0; r < tildes; r++) txt[k++] = tildes >= 3 ? '-' : ' '; tildes = 0; }
            if (++zeros >= 8) break; txt[k++] = '\n'; continue;
        }
        zeros = 0;
        char ch;
        if (x >= 1 && x <= 26) ch = (char)('a' + x - 1);
        else if (x >= 0x41 && x <= 0x5a) ch = (char)x;
        else if (x >= 32 && x < 64) ch = (char)x;
        else ch = '~';
        if (ch == '~') { tildes++; continue; }
        if (tildes) { for (int r = 0; r < tildes; r++) txt[k++] = tildes >= 3 ? '-' : ' '; tildes = 0; }
        txt[k++] = ch;
    }
    while (k && txt[k - 1] == '\n') k--;
    txt[k++] = '\n';
    write_file(out, txt, (size_t)k);
    app_log("extracted the C64 instruction manual from the trainer edition");
    free(txt); free(t);
}

static void scan_blob(const char *name, const uint8_t *b, size_t n, int depth) {
    const char *ext = ext_of(name);
    if (ieq(ext, "zip") && depth < 3) {
        zip_entry e[128];
        int k = zip_list(b, n, e, 128);
        for (int i = 0; i < k; i++) {
            size_t ol; uint8_t *o = zip_extract(b, n, &e[i], &ol);
            if (o) { char nm[600]; snprintf(nm, sizeof nm, "%s/%s", name, e[i].name); scan_blob(nm, o, ol, depth + 1); free(o); }
        }
        return;
    }
    if (ieq(ext, "t64") || ieq(ext, "d64") || ieq(ext, "prg") || ieq(ext, "p00")) {
        c64_media md;
        if (media_c64_open(b, n, ext, &md) == 0) {
            int g = media_c64_pick_game(&md);
            int cand[64]; int nc = 0;
            for (int i = 0; i < md.n; i++) {
                char up[17]; int k2; for (k2 = 0; md.files[i].name[k2]; k2++) up[k2] = (char)toupper((unsigned char)md.files[i].name[k2]); up[k2] = 0;
                if (strstr(up, "FORCE") && !strstr(up, "PIC") && !strstr(up, "NOTE") && !strstr(up, "DOC") && media_c64_sys_addr(&md.files[i]) >= 0 && md.files[i].len > 16000) cand[nc++] = i;
            }
            if (!nc && g >= 0) cand[nc++] = g;
            for (int ci = 0; ci < nc; ci++) {
                c64_file *f = &md.files[cand[ci]];
                uint32_t crc = crc32_buf(f->data, (size_t)f->len);
                uint8_t *buf = (uint8_t *)malloc((size_t)f->len + 2);
                buf[0] = (uint8_t)f->load; buf[1] = (uint8_t)(f->load >> 8);
                memcpy(buf + 2, f->data, (size_t)f->len);
                add_version(0, crc, name, buf, (size_t)f->len + 2);
                if (crc == 0x043155ea) extract_manual(buf, (size_t)f->len + 2);
                free(buf);
                /* the release's title picture ("... PIC") is a separate program on this kind of release */
                for (int i = 0; i < md.n; i++) {
                    c64_file *pf = &md.files[i];
                    char up[17]; int k2; for (k2 = 0; pf->name[k2]; k2++) up[k2] = (char)toupper((unsigned char)pf->name[k2]); up[k2] = 0;
                    if (!strstr(up, "PIC") || media_c64_sys_addr(pf) < 0) continue;
                    char pp[300]; snprintf(pp, sizeof pp, "%s/data/c64_%08x_pic.prg", A.base, crc);
                    uint8_t *pb = (uint8_t *)malloc((size_t)pf->len + 2);
                    pb[0] = (uint8_t)pf->load; pb[1] = (uint8_t)(pf->load >> 8); memcpy(pb + 2, pf->data, (size_t)pf->len);
                    write_file(pp, pb, (size_t)pf->len + 2); free(pb);
                    break;
                }
            }
            media_c64_free(&md);
        }
        return;
    }
    if (ieq(ext, "woz") && n > 12 && !memcmp(b, "WOZ", 3)) {
        uint32_t crc = crc32_buf(b, n);
        int known = 0;
        for (size_t k = 0; k < sizeof KNOWN / sizeof KNOWN[0]; k++) if (KNOWN[k].crc == crc) known = 1;
        /* unknown WOZ files are accepted when their META chunk names Force 7 */
        int named = 0;
        for (size_t i = 0; i + 7 < n && !named; i++) if (!memcmp(b + i, "Force 7", 7) || !memcmp(b + i, "Force Seven", 11)) named = 1;
        if (known || named) add_version(1, crc, name, b, n);
        return;
    }
    if (ieq(ext, "dsk") || ieq(ext, "do") || ieq(ext, "po") || ieq(ext, "2mg")) {
        static uint8_t dsk[143360];
        if (media_a2_normalise(b, n, ext, dsk) == 0 && media_a2_identify(dsk)) add_version(1, crc32_buf(dsk, sizeof dsk), name, dsk, sizeof dsk);
    }
}

static void scan_cb(void *u, const char *path) {
    (void)u;
    if (strstr(path, "_pic.prg")) return;
    size_t n; uint8_t *b = read_file(path, &n);
    if (!b) return;
    scan_blob(path, b, n, 0);
    free(b);
}

static void rescan(void) {
    A.n_ver = 0;
    char d[300];
    snprintf(d, sizeof d, "%s/roms", A.base); plat_list_dir(d, scan_cb, NULL);
    /* previously extracted data also counts (originals may have been removed) */
    snprintf(d, sizeof d, "%s/data", A.base);
    plat_list_dir(d, scan_cb, NULL);
    A.opt.version_idx = 0;
    /* prefer last used, else first playable */
    for (int i = 0; i < A.n_ver; i++) { char c[16]; snprintf(c, sizeof c, "%08x", A.ver[i].crc); if (!strcmp(c, A.opt.last_crc)) { A.opt.version_idx = i; break; } }
    if (A.n_ver && !A.ver[A.opt.version_idx].playable) for (int i = 0; i < A.n_ver; i++) if (A.ver[i].playable) { A.opt.version_idx = i; break; }
}

static int file_exists(const char *p) { FILE *f = p && *p ? fopen(p, "rb") : NULL; if (f) fclose(f); return f != NULL; }

/* ---------------- sound plumbing ---------------- */
static void a2_to_sid(uint16_t site);
static void midi_cb(void *u, uint8_t st, uint8_t d1, uint8_t d2) { (void)u; plat_midi_send(st, d1, d2); }

static void sid_hook(void *u, int reg, uint8_t v, uint16_t pc, uint64_t cycle) {
    (void)u;
    int d = (int)(cycle - A.last_sid_cycle);
    if (d > 0 && d < 100000) snd_clock(&A.snd, d);
    A.last_sid_cycle = cycle;
    snd_sid_write(&A.snd, reg, v, pc);
}
static void spk_hook(void *u, uint64_t cycle) { (void)u; snd_speaker(&A.snd, cycle); }

/* Apple: the game's own sound routines drive FM / MIDI (its speaker output is clicks, not tones) */
static void a2_sound_hook(void *u, int idx) {
    (void)u;
    apple2 *m = A.a;
    if (!m || !m->lc_read) return;
    static const uint8_t sig[5] = {0xa4, 0x02, 0xb9, 0xe0, 0xdc};
    if (memcmp(&m->main[0xdb2e], sig, 5)) return;
    if (A.side.ok) {
        A.side_live = 1;
        if (idx == 1) {
            const uint8_t *stk = m->altzp ? m->aux : m->main;
            uint16_t ret = (uint16_t)(stk[0x100 | (uint8_t)(m->cpu.s + 1)] | (stk[0x100 | (uint8_t)(m->cpu.s + 2)] << 8));
            a2_to_sid((uint16_t)(ret - 2));
        }
        return;
    }
    if (idx == 0) snd_apple_step(&A.snd, m->main[(uint16_t)(0xdce0 + m->main[2])]);
    else snd_apple_event(&A.snd, m->cpu.x, m->cpu.y);
}

/* C64: at the game's entry point, put the player's name where the original loader left it */
/* ---- Silicon Force / Future Projects C64 game image: cheats and end-of-game panel ---- */
static const char *CHEAT_NAMES[6] = {"OFF", "INFINITE HEALTH", "NO FATIGUE", "INFINITE AMMO", "HEALTH + AMMO", "ALL"};
static const int CHEAT_MASK[6] = {0, 1, 2, 4, 5, 7};   /* bit0 health, bit1 fatigue, bit2 rounds/grenades/flame */
static int fp_game(void) {
    return A.running_platform == 0 && A.running_idx >= 0 && A.ver[A.running_idx].known && A.ver[A.running_idx].known->fp_game;
}
static void apply_cheats(void) {
    if (!fp_game() || !A.game_entered) return;
    int mk = CHEAT_MASK[A.opt.cheats % 6];
    /* the game's own DEC instructions become LDA (same trick the D64 release's trainer uses) */
    static const struct { uint16_t a; int bit; } P[] = {{0x1c37, 1}, {0x1f2f, 1}, {0x1c19, 2}, {0x2c56, 4}, {0x2c3d, 4}, {0x2c49, 4}};
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) A.c->ram[P[i].a] = (mk & P[i].bit) ? 0xa5 : 0xc6;
    char m[64]; snprintf(m, sizeof m, "cheats: %s", CHEAT_NAMES[A.opt.cheats % 6]); app_log(m);
}
static void fp_read_stats(void) {
    uint8_t *r = A.c->ram;
    const int *initial = A.humans_initial;
    int cur = r[0x1c], alive = 0;
    for (int i = 0; i < 7; i++) {
        int cond = (i == cur) ? r[0x58] : r[(uint16_t)(0x0c24 + r[0x0be0 + i] + 0x15)];
        if (cond != 4) alive |= 1 << i;
    }
    int total = 0, left = 0, done = 0;
    for (int i = 0; i < 6; i++) {
        int rem = (i == r[0x62]) ? r[0x56] : r[0x1542 + i];
        total += initial[i]; left += rem; if (!rem) done++;
    }
    A.stats.alive_mask = alive; A.stats.completed = done; A.stats.total = total; A.stats.saved = total - left;
    for (int i = 0; i < 6; i++) { int d = r[0x66 + i]; A.stats.score[i] = (char)('0' + (d <= 9 ? d : 0)); }
    A.stats.score[6] = 0;
}
static void enter_stats(void) {
    memcpy(A.stats_bg, A.c->fb, sizeof A.stats_bg);
    snd_all_notes_off(&A.snd);
    A.mode = MODE_STATS;
    char m[160]; snprintf(m, sizeof m, "end of game: alive mask %02x, score %s, levels %d, saved %d/%d", A.stats.alive_mask, A.stats.score, A.stats.completed, A.stats.saved, A.stats.total);
    app_log(m);
}
/* Shift+F7 (reset) goes through $0A03, the original loader's end-of-game entry */
static void c64_reset_hook(void *u, int idx);

static void c64_entry_hook(void *u, int idx) {
    (void)u;
    if (idx == 1) { c64_reset_hook(u, idx); return; }
    A.game_entered = 1; A.end_timer = 0; A.entry_frames = 0; A.humans_captured = 0;
    apply_cheats();
    if (!A.c || !A.name_addr || !A.name_len) return;
    for (int i = 0; i < 20; i++) A.c->ram[(uint16_t)(A.name_addr + i)] = (uint8_t)(i < A.name_len ? A.player_name[i] : '@');
    char m[64]; snprintf(m, sizeof m, "player name set: %s", A.player_name); app_log(m);
}

static int need_midi(void) {
    if (A.running_platform == 1) return A.opt.a2_sound == 2;
    return A.opt.music_dev == DEV_MIDI || A.opt.sfx_dev == DEV_MIDI;
}

static void apply_sound(void) {
    if (A.running_platform < 0) return;
    if (need_midi()) {
        if (A.midi_open_port != A.opt.midi_port + 1) {
            plat_midi_close();
            if (plat_midi_open(A.opt.midi_port) == 0) A.midi_open_port = A.opt.midi_port + 1;
            else { A.midi_open_port = 0; toast("MIDI port could not be opened"); }
        }
    }
    A.snd.midi = midi_cb;
    if (A.running_platform == 0) {
        snd_set_devices(&A.snd, A.opt.music_dev, A.opt.sfx_dev);
        A.c->sid.model8580 = A.opt.sid8580;
        A.snd.sid_music.model8580 = A.snd.sid_sfx.model8580 = A.opt.sid8580;
    } else {
        int d = A.opt.a2_sound == 0 ? DEV_ORIGINAL : A.opt.a2_sound == 1 ? DEV_FM : A.opt.a2_sound == 2 ? DEV_MIDI : DEV_ORIGINAL; /* C64 SID: speaker until the game starts */
        if (A.opt.a2_sound == 3 && !A.side.ok) d = DEV_ORIGINAL; /* no C64 version: speaker */
        snd_set_devices(&A.snd, d == DEV_MIDI ? DEV_MIDI : DEV_OFF, d == DEV_MIDI ? DEV_MIDI : d);
    }
    A.snd.master = A.opt.volume / 8.0f;
}

static void c64_reset_hook(void *u, int idx) {
    (void)u; (void)idx;
    if (!fp_game() || !A.game_entered || A.mode != MODE_GAME) return;
    fp_read_stats();
    A.end_timer = -1; /* show the panel at the end of this frame */
}

static int find_sid_source(void) {
    for (int i = 0; i < A.n_ver; i++) if (A.ver[i].platform == 0 && A.ver[i].known && A.ver[i].known->fp_game) return i;
    return -1;
}

/* Apple sound-start call sites (identified by return address) -> C64 effects */
static void a2_to_sid(uint16_t site) {
    switch (site) {
    case 0xe722: case 0xe797: case 0xe7f5: case 0xe85c: sidecar_event(&A.side, SC_SHOT, 0); break; /* shots */
    case 0xe9e6: sidecar_event(&A.side, SC_SHOT, 6); break;                                      /* grenade thrown */
    case 0xe4a5: case 0xe511: sidecar_event(&A.side, SC_HIT, 6); break;                          /* explosion */
    case 0xe0c6: case 0xe108: sidecar_event(&A.side, SC_HIT, 2); break;                          /* alien hit */
    case 0xfb53: sidecar_event(&A.side, SC_HIT, 5); break;                                       /* human lost */
    case 0xe1c7: case 0xfb95: case 0xfbe8: sidecar_event(&A.side, SC_RESCUE, 0); break;          /* human rescued */
    case 0xd0e5: case 0xe229: sidecar_event(&A.side, SC_TELEPORT, 0); break;                     /* teleport */
    case 0xd14c: case 0xe88f: sidecar_event(&A.side, SC_SELECT, 0); break;                       /* crew select */
    case 0xf59f: case 0xf618: sidecar_event(&A.side, SC_HIT, 3); break;
    default: break;                                                                              /* footsteps, menu beeps */
    }
}

/* ---------------- start / stop ---------------- */
static void stop_game(void) {
    if (A.a && A.a->disk.dirty && A.running_idx >= 0) {
        a2_flush_disk(A.a);
        char p[400]; snprintf(p, sizeof p, "%s/saves/apple2_%08x_disk.dsk", A.base, A.ver[A.running_idx].crc);
        write_file(p, A.a->disk.dsk, 143360);
        A.a->disk.dirty = 0;
    }
    snd_all_notes_off(&A.snd);
    free(A.c); A.c = NULL;
    free(A.intro); A.intro = NULL;
    sidecar_free(&A.side);
    if (A.a && A.a->woz) { free(A.a->woz->blob); free(A.a->woz); }
    free(A.a); A.a = NULL;
    rewind_free(&A.rw);
    free(A.state_tmp); A.state_tmp = NULL;
    A.running_platform = -1; A.running_idx = -1;
}

static void start_game(int idx) {
    stop_game();
    found_version *v = &A.ver[idx];
    size_t n; uint8_t *d = read_file(v->data_path, &n);
    if (!d) { toast("could not read extracted data - rescan the roms folder"); return; }
    const known_release *k = v->known;
    if (v->platform == 0) {
        A.c = (c64 *)calloc(1, sizeof(c64));
        A.c->log = app_log;
        c64_init(A.c, A.opt.c64_ntsc, AUDIO_RATE);
        uint16_t load = (uint16_t)(d[0] | (d[1] << 8));
        int end = c64_load_prg(A.c, d + 2, (int)n - 2, 0, load);
        c64_file f; memset(&f, 0, sizeof f); f.load = load; f.data = d + 2; f.len = (int)n - 2;
        int sys = media_c64_sys_addr(&f);
        if (sys < 0) sys = load; /* machine-code file: jump to its load address */
        c64_start_basic_sys(A.c, (uint16_t)sys, (uint16_t)end);
        if (k && A.opt.skip_crack && k->skip_from) { A.c->bp_from[0] = k->skip_from; A.c->bp_to[0] = k->skip_to; A.c->n_bp = 1; }
        if (k && A.opt.skip_crack && k->skip2_from) { A.c->bp_from[A.c->n_bp] = k->skip2_from; A.c->bp_to[A.c->n_bp] = k->skip2_to; A.c->n_bp++; }
        A.game_entered = 0; A.end_timer = 0;
        A.c->watch_pc = k ? k->entry : 0;
        A.name_addr = k ? k->name_addr : 0;
        if (k && k->entry) { A.c->hook_pc[0] = k->entry; A.c->n_hook = 1; A.c->hook_fn = c64_entry_hook; A.c->hook_user = NULL; }
        if (k && k->fp_game) { A.c->hook_pc[1] = 0x0a03; A.c->n_hook = 2; }
        snd_init(&A.snd, 0, A.opt.c64_ntsc ? 1022727.0 : 985248.0, AUDIO_RATE);
        if (k && k->music_hi) snd_set_classifier(&A.snd, k->music_lo, k->music_hi, k->sfx_lo, k->sfx_hi);
        A.c->sid_hook = sid_hook;
        A.last_sid_cycle = 0;
        A.running_platform = 0;
        rewind_init(&A.rw, c64_state_size(), A.opt.rewind ? 48u << 20 : 0);
        A.state_tmp = (uint8_t *)malloc(c64_state_size());
        A.mode = (A.opt.skip_crack && k && k->entry) ? MODE_BOOTING : MODE_GAME;
        A.intro_boot_done = A.mode != MODE_BOOTING;
        A.intro_stage = 3;
        if (!A.restart_to_name) { A.name_len = 0; A.player_name[0] = 0; }
        if (A.restart_to_name && k && k->name_addr) {
            A.intro_stage = 2; A.intro_frames = 0; A.mode = MODE_INTRO; A.intro_boot_done = 1;
        } else if (A.opt.c64_intro == 1 && k && k->name_addr) {
            /* recreated original loader screens: copyright, credits, story + name entry (stripped from this release) */
            A.intro_stage = 0; A.intro_frames = 0; A.mode = MODE_INTRO;
            A.intro_boot_done = 1; /* don't unpack until the name is in */
                    }
        if (A.opt.c64_intro && file_exists(v->pic_path)) {
            size_t pn; uint8_t *pd = read_file(v->pic_path, &pn);
            if (pd && pn > 2) {
                A.intro = (c64 *)calloc(1, sizeof(c64));
                c64_init(A.intro, A.opt.c64_ntsc, AUDIO_RATE);
                uint16_t pl = (uint16_t)(pd[0] | (pd[1] << 8));
                int pe = c64_load_prg(A.intro, pd + 2, (int)pn - 2, 0, pl);
                c64_file pf; memset(&pf, 0, sizeof pf); pf.load = pl; pf.data = pd + 2; pf.len = (int)pn - 2;
                c64_start_basic_sys(A.intro, (uint16_t)media_c64_sys_addr(&pf), (uint16_t)pe);
                if (A.intro_stage == 3) A.intro_frames = 0;
                A.mode = MODE_INTRO;
                if (A.restart_to_name && A.intro_stage == 3) { free(A.intro); A.intro = NULL; A.mode = MODE_BOOTING; }
            }
            free(pd);
        }
    } else {
        A.a = (apple2 *)calloc(1, sizeof(apple2));
        A.a->log = app_log;
        a2_init(A.a, AUDIO_RATE);
        char p[400]; snprintf(p, sizeof p, "%s/saves/apple2_%08x_disk.dsk", A.base, v->crc);
        size_t sn; uint8_t *saved = read_file(p, &sn);
        if (n > 12 && !memcmp(d, "WOZ", 3)) {
            if (a2_insert_woz(A.a, d, n)) { toast("WOZ IMAGE COULD NOT BE READ"); free(saved); free(d); free(A.a); A.a = NULL; return; }
        } else a2_insert_disk(A.a, (saved && sn == 143360) ? saved : d);
        free(saved);
        if (k && A.opt.skip_crack && k->skip_from) { A.a->bp_from[0] = k->skip_from; A.a->bp_to[0] = k->skip_to; A.a->n_bp = 1; }
        a2_boot(A.a);
        A.a->speaker_hook = spk_hook;
        A.side_live = 0;
        if (A.opt.a2_sound == 3) {
            int si = find_sid_source();
            size_t sn2 = 0; uint8_t *sd = si >= 0 ? read_file(A.ver[si].data_path, &sn2) : NULL;
            if (sd) {
                const known_release *sk = A.ver[si].known;
                c64_file f2; memset(&f2, 0, sizeof f2); f2.load = (uint16_t)(sd[0] | (sd[1] << 8)); f2.data = sd + 2; f2.len = (int)sn2 - 2;
                int sys = media_c64_sys_addr(&f2);
                if (sidecar_init(&A.side, sd, sn2, (uint16_t)sys, sk->skip_from, sk->skip_to, sk->skip2_from, sk->skip2_to, sk->entry, A.opt.sid8580) == 0)
                    app_log("C64 SID sound for the Apple version: ready");
                else toast("C64 SOUND COULD NOT BE PREPARED - USING SPEAKER");
                free(sd);
            } else toast("C64 SOUND NEEDS A C64 VERSION IN ROMS");
        }
        A.a->hook_pc[0] = 0xdb2e; A.a->hook_pc[1] = 0xdb59; A.a->n_hook = 2;
        A.a->hook_fn = a2_sound_hook; A.a->hook_user = NULL;
        A.a->mono = A.opt.a2_monitor;
        snd_init(&A.snd, 1, 1020484.0, AUDIO_RATE);
        A.running_platform = 1;
        rewind_init(&A.rw, a2_state_size(), A.opt.rewind ? 64u << 20 : 0);
        A.state_tmp = (uint8_t *)malloc(a2_state_size());
        A.mode = MODE_GAME;
    }
    free(d);
    A.running_idx = idx;
    A.restart_to_name = 0;
    A.booting_frames = 0;
    apply_sound();
    opt_save();
    char msg[200]; snprintf(msg, sizeof msg, "started %s", v->label); app_log(msg);
}

/* ---------------- save states ---------------- */
static void slot_path(char *p, size_t n, int slot) {
    snprintf(p, n, "%s/saves/%s_%08x_slot%d.f7s", A.base, A.running_platform ? "apple2" : "c64", A.ver[A.running_idx].crc, slot);
}
static size_t state_size(void) { return A.running_platform ? a2_state_size() : c64_state_size(); }
static void capture(uint8_t *buf) { if (A.running_platform) a2_save_state(A.a, buf); else c64_save_state(A.c, buf); }
static void restore(const uint8_t *buf) {
    if (A.running_platform) a2_load_state(A.a, buf); else c64_load_state(A.c, buf);
    snd_all_notes_off(&A.snd);
    if (A.running_platform == 0) A.last_sid_cycle = A.c->cpu.cycles;
}

static void save_state(void) {
    size_t n = state_size();
    uint8_t *raw = (uint8_t *)malloc(n), *enc = (uint8_t *)malloc(rle_bound(n));
    capture(raw);
    size_t el = rle_xor_encode(raw, NULL, n, enc);
    char p[400]; slot_path(p, sizeof p, A.slot);
    FILE *f = fopen(p, "wb");
    if (f) {
        uint32_t hdr[4] = {0x37465346u /* "FSF7" */, 1, (uint32_t)n, (uint32_t)el};
        fwrite(hdr, sizeof hdr, 1, f); fwrite(enc, 1, el, f); fclose(f);
        char m[64]; snprintf(m, sizeof m, "STATE SAVED TO SLOT %d", A.slot); toast(m);
    } else toast("COULD NOT WRITE SAVE FILE");
    free(raw); free(enc);
}
static void load_state(void) {
    char p[400]; slot_path(p, sizeof p, A.slot);
    size_t n; uint8_t *b = read_file(p, &n);
    char m[64];
    if (!b || n < 16) { snprintf(m, sizeof m, "SLOT %d IS EMPTY", A.slot); toast(m); free(b); return; }
    uint32_t hdr[4]; memcpy(hdr, b, 16);
    if (hdr[0] != 0x37465346u || hdr[2] != state_size()) { toast("SAVE IS FROM A DIFFERENT BUILD/VERSION"); free(b); return; }
    uint8_t *raw = (uint8_t *)calloc(hdr[2], 1);
    rle_xor_decode(b + 16, hdr[3], raw, hdr[2]);
    restore(raw);
    rewind_reset(&A.rw);
    free(raw); free(b);
    snprintf(m, sizeof m, "STATE LOADED FROM SLOT %d", A.slot); toast(m);
}

/* ---------------- drawing ---------------- */
static void draw_char(uint32_t *fb, int fw, int fh, int x, int y, int ch, uint32_t col, int scale) {
    ch = toupper(ch);
    if (ch < 0x20 || ch > 0x5f) ch = '?';
    const unsigned char *g = font5x7[ch - 0x20];
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
        if (!((g[r] >> (7 - c)) & 1)) continue;
        for (int sy = 0; sy < scale; sy++) for (int sx = 0; sx < scale; sx++) {
            int px = x + c * scale + sx, py = y + r * scale + sy;
            if (px >= 0 && px < fw && py >= 0 && py < fh) fb[py * fw + px] = col;
        }
    }
}
static void draw_text(uint32_t *fb, int fw, int fh, int x, int y, const char *s, uint32_t col, int scale) {
    for (; *s; s++, x += 8 * scale) draw_char(fb, fw, fh, x, y, *s, col, scale);
}
static void fill(uint32_t *fb, int fw, int fh, int x, int y, int w, int h, uint32_t col) {
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) if (i >= 0 && i < fw && j >= 0 && j < fh) fb[j * fw + i] = col;
}


/* ---------------- recreated C64 loader screens ---------------- */
static const uint32_t C64PAL[16] = {
    0xff000000, 0xffffffff, 0xff68372b, 0xff70a4b2, 0xff6f3d86, 0xff588d43, 0xff352879, 0xffb8c76f,
    0xff6f4f25, 0xff433900, 0xff9a6759, 0xff444444, 0xff6c6c6c, 0xff9ad284, 0xff6c5eb5, 0xff959595};
static const unsigned char GLYPH_REG[8] = {0x3c, 0x42, 0xb9, 0xa5, 0xb9, 0xa5, 0x42, 0x3c};
static const unsigned char GLYPH_TM[8] = {0xe9, 0x4f, 0x49, 0x49, 0x00, 0x00, 0x00, 0x00};

static void c64_glyph(uint32_t *fb, int row, int col, const unsigned char *g, int colour) {
    int x0 = 32 + col * 8, y0 = 35 + row * 8;
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++)
        if ((g[r] >> (7 - c)) & 1) { int x = x0 + c, y = y0 + r; if (x < C64_FB_W && y < C64_FB_H) fb[y * C64_FB_W + x] = C64PAL[colour]; }
}
static void c64_text(uint32_t *fb, int row, int col, const char *str, int colour) {
    for (; *str; str++, col++) {
        unsigned char ch = (unsigned char)*str;
        if (ch >= 'a' && ch <= 'z') c64_glyph(fb, row, col, font5x7_lower[ch - 'a'], colour);
        else if (ch >= 0x20 && ch < 0x60) c64_glyph(fb, row, col, font5x7[ch - 0x20], colour);
    }
}
static void c64_screen(uint32_t *fb, int bg) { for (int i = 0; i < C64_FB_W * C64_FB_H; i++) fb[i] = C64PAL[bg]; }

static void draw_loader_screen(uint32_t *fb) {
    switch (A.intro_stage) {
    case 0:
        c64_screen(fb, 3);
        c64_text(fb, 6, 25, "(TM)", 8);
        c64_text(fb, 7, 15, "Force Seven", 10);
        c64_text(fb, 8, 2, "Copr. 1987 Superior Quality Software", 6);
        c64_text(fb, 9, 11, "All Rights Reserved", 6);
        c64_text(fb, 12, 15, "Force Seven", 6);
        c64_text(fb, 13, 12, "is a trademark of", 6);
        c64_text(fb, 14, 8, "Superior Quality Software", 6);
        c64_text(fb, 17, 16, "Datasoft", 0);
        c64_text(fb, 18, 6, "is a registered trademark of", 0);
        c64_text(fb, 19, 10, "IntelliCreations, Inc.", 0);
        break;
    case 1:
        c64_screen(fb, 11);
        c64_glyph(fb, 5, 19, GLYPH_REG, 7);
        c64_text(fb, 6, 11, "Datasoft Presents:", 7);
        c64_text(fb, 8, 14, "Force Seven", 7);
        c64_glyph(fb, 8, 25, GLYPH_TM, 7);
        c64_text(fb, 12, 7, "Designed and Programmed by", 13);
        c64_text(fb, 13, 1, "Ken Grant - Superior Quality Software", 13);
        c64_text(fb, 15, 10, "Music - Rob Sisinni", 13);
        c64_text(fb, 16, 7, "Title Screen - Sean Grant", 13);
        c64_text(fb, 19, 16, "Datasoft", 15);
        c64_text(fb, 20, 6, "is a registered trademark of", 15);
        c64_text(fb, 21, 9, "IntelliCreations, Inc.", 15);
        break;
    default: {
        static const char *story[7] = {"You are the Commander of a specially", "trained squadron consisting of seven", "crew members.  You are ordered to",
                                       "infiltrate the energy production plant", "on the planet \"KARIS\".  You must then", "free any survivors and destroy all",
                                       "Hostile Alien Forms."};
        static const int scol[7] = {2, 2, 3, 1, 1, 3, 10};
        c64_screen(fb, 11);
        for (int i = 0; i < 7; i++) c64_text(fb, 4 + i * 2, scol[i], story[i], 13);
        c64_text(fb, 19, 4, "User's Name:", 7);
        for (int i = 0; i < 20; i++) {
            if (i < A.name_len) { char t[2] = {A.player_name[i], 0}; c64_text(fb, 19, 17 + i, t, 1); }
            else c64_text(fb, 19, 17 + i, ".", 14);
        }
        if (A.name_len < 20 && (A.intro_frames / 16) & 1) { /* cursor */
            int x0 = 32 + (17 + A.name_len) * 8, y0 = 35 + 19 * 8;
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) fb[(y0 + r) * C64_FB_W + x0 + c] = C64PAL[1];
        }
    } break;
    }
}

static void loader_next(void) {
    if (A.intro_stage < 2) { A.intro_stage++; A.intro_frames = 0; return; }
    /* name entered: start the game unpacking behind the title picture */
    A.intro_stage = 3; A.intro_frames = 0;
    A.intro_boot_done = !(A.opt.skip_crack && A.running_idx >= 0 && A.ver[A.running_idx].known && A.ver[A.running_idx].known->entry);
    if (!A.intro) A.mode = A.intro_boot_done ? MODE_GAME : MODE_BOOTING;
}

static void loader_char(int ch) {
    if (A.intro_stage != 2) return;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    int ok = (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '.' || ch == '\'' || ch == '-';
    if (ok && A.name_len < 20 && !(ch == ' ' && A.name_len == 0)) { A.player_name[A.name_len++] = (char)ch; A.player_name[A.name_len] = 0; }
}

/* ---------------- C64 manual viewer ---------------- */
static void draw_text_mixed(uint32_t *fb, int fw, int fh, int x, int y, const char *s, uint32_t col) {
    for (; *s; s++, x += 8) {
        unsigned char ch = (unsigned char)*s;
        const unsigned char *g = NULL;
        if (ch >= 'a' && ch <= 'z') g = font5x7_lower[ch - 'a'];
        else if (ch >= 0x20 && ch < 0x60) g = font5x7[ch - 0x20];
        else continue;
        for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++)
            if ((g[r] >> (7 - c)) & 1) { int px = x + c, py = y + r; if (px < fw && py < fh) fb[py * fw + px] = col; }
    }
}
static void open_manual(void) {
    char mp[300]; snprintf(mp, sizeof mp, "%s/data/c64_manual.txt", A.base);
    size_t n; uint8_t *b = read_file(mp, &n);
    if (!b) return;
    free(A.manual); free(A.manual_line);
    A.manual = (char *)malloc(n * 2 + 2);
    A.manual_line = (char **)malloc(sizeof(char *) * (n + 2));
    A.manual_lines = 0;
    /* word-wrap at 76 columns */
    size_t i = 0; char *o = A.manual;
    while (i < n) {
        size_t e = i; while (e < n && b[e] != '\n') e++;
        size_t ls = i;
        do {
            size_t len = e - ls, cut = len;
            if (len > 76) { cut = 76; while (cut > 20 && b[ls + cut] != ' ') cut--; if (cut <= 20) cut = 76; }
            A.manual_line[A.manual_lines++] = o;
            memcpy(o, b + ls, cut); o += cut; *o++ = 0;
            ls += cut; while (ls < e && b[ls] == ' ') ls++;
        } while (ls < e);
        if (e == i) { A.manual_line[A.manual_lines++] = o; *o++ = 0; }
        i = e + 1;
    }
    free(b);
    A.manual_top = 0;
    A.mode = MODE_MANUAL;
}
static void draw_manual(void) {
    uint32_t *fb = A.ui;
    for (int i = 0; i < UI_W * UI_H; i++) fb[i] = 0xff000000;
    for (int r = 0; r < 46 && A.manual_top + r < A.manual_lines; r++)
        draw_text_mixed(fb, UI_W, UI_H, 16, 4 + r * 8, A.manual_line[A.manual_top + r], 0xffffffff);
    fill(fb, UI_W, UI_H, 0, UI_H - 18, UI_W, 18, 0xff334477);
    char b[96]; snprintf(b, sizeof b, "UP/DOWN/PGUP/PGDN SCROLL   ESC BACK        LINE %d/%d", A.manual_top + 1, A.manual_lines);
    draw_text(fb, UI_W, UI_H, 16, UI_H - 13, b, 0xffffcc33, 1);
}
static void manual_key(int key) {
    int page = 40;
    if (key == AK_UP) A.manual_top--;
    else if (key == AK_DOWN) A.manual_top++;
    else if (key == AK_PGUP || key == AK_LEFT) A.manual_top -= page;
    else if (key == AK_PGDN || key == AK_RIGHT || key == AK_SPACE) A.manual_top += page;
    else if (key == AK_ESCAPE || key == AK_RETURN) { A.mode = MODE_LAUNCHER; return; }
    if (A.manual_top > A.manual_lines - 40) A.manual_top = A.manual_lines - 40;
    if (A.manual_top < 0) A.manual_top = 0;
}

/* ---------------- end-of-game panel (C64) ---------------- */
static void draw_stats(void) {
    static uint32_t fb[C64_FB_W * C64_FB_H];
    memcpy(fb, A.stats_bg, sizeof fb);
    /* panel box: rows 7..16 */
    int x0 = 32, y0 = 35 + 7 * 8, w = 320, h = 10 * 8;
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) fb[y * C64_FB_W + x] = C64PAL[0];
    for (int x = x0; x < x0 + w; x++) { fb[(y0 + 2) * C64_FB_W + x] = C64PAL[14]; fb[(y0 + h - 3) * C64_FB_W + x] = C64PAL[14]; }
    for (int y = y0 + 2; y < y0 + h - 2; y++) { fb[y * C64_FB_W + x0 + 2] = C64PAL[14]; fb[y * C64_FB_W + x0 + w - 3] = C64PAL[14]; }
    char line[64];
    c64_text(fb, 9, 7, "SQUADRON STATISTICS", 7);
    for (int i = 0; i < 7; i++) if (A.stats.alive_mask & (1 << i)) c64_text(fb, 9, 27 + i, "X", 1);
    snprintf(line, sizeof line, "SCORE: %s    COMPLETED LEVELS: %d", A.stats.score, A.stats.completed);
    c64_text(fb, 11, 2, line, 13);
    snprintf(line, sizeof line, "TOTAL HUMANS: %03d  HUMANS SAVED: %03d", A.stats.total, A.stats.saved);
    c64_text(fb, 12, 2, line, 13);
    if ((A.intro_frames / 25) & 1) c64_text(fb, 14, 2, "HIT FIRE BUTTON TO START A NEW GAME", 1);
    else c64_text(fb, 14, 2, "HIT FIRE BUTTON TO START A NEW GAME", 15);
    A.out = fb; A.out_w = C64_FB_W; A.out_h = C64_FB_H; A.out_aspect = 4.0f / 3.0f;
}
static void stats_new_game(void) {
    int idx = A.running_idx;
    A.restart_to_name = 1;
    start_game(idx);
}

/* ---------------- launcher ---------------- */
enum { MI_RESUME, MI_VERSION, MI_BOOT, MI_INTRO, MI_CHEATS, MI_MANUAL, MI_PRESET, MI_MUSIC, MI_SFX, MI_A2SOUND, MI_SID, MI_MIDI, MI_SCALE, MI_SCAN, MI_MONITOR, MI_REWIND, MI_FASTDISK, MI_VOLUME, MI_START, MI_RESCAN, MI_QUIT, MI_COUNT };

static int item_visible(int i) {
    int plat = A.n_ver ? A.ver[A.opt.version_idx].platform : 0;
    if (i == MI_RESUME) return A.running_platform >= 0;
    if (!A.n_ver && i != MI_RESCAN && i != MI_QUIT) return 0;
    if (plat == 0 && (i == MI_A2SOUND || i == MI_MONITOR || i == MI_FASTDISK)) return 0;
    if (i == MI_CHEATS) return plat == 0 && A.ver[A.opt.version_idx].known && A.ver[A.opt.version_idx].known->fp_game;
    if (i == MI_MANUAL) { char mp[300]; snprintf(mp, sizeof mp, "%s/data/c64_manual.txt", A.base); return file_exists(mp); }
    if (i == MI_INTRO) return plat == 0 && (file_exists(A.ver[A.opt.version_idx].pic_path) || (A.ver[A.opt.version_idx].known && A.ver[A.opt.version_idx].known->name_addr));
    if (plat == 1 && (i == MI_PRESET || i == MI_MUSIC || i == MI_SFX || i == MI_SID)) return 0;
    if (i == MI_MIDI) return plat == 0 ? (A.opt.music_dev == DEV_MIDI || A.opt.sfx_dev == DEV_MIDI) : A.opt.a2_sound == 2;
    return 1;
}

static const char *dev_name(int d, int sfx) {
    switch (d) {
    case DEV_ORIGINAL: return "SID";
    case DEV_FM: return "FM (OPL2)";
    case DEV_MIDI: return "GENERAL MIDI";
    case DEV_DIGI: return sfx ? "SOUND BLASTER DIGITAL" : "?";
    default: return "OFF";
    }
}

static void item_text(int i, char *buf, size_t n) {
    options *o = &A.opt;
    switch (i) {
    case MI_RESUME: snprintf(buf, n, "RESUME GAME"); break;
    case MI_VERSION: snprintf(buf, n, "VERSION: %s", A.n_ver ? A.ver[o->version_idx].label : "-"); break;
    case MI_BOOT: snprintf(buf, n, "BOOT: %s", o->skip_crack ? "SKIP CRACK INTRO (CLEAN)" : "ORIGINAL (WITH CRACK INTRO)"); break;
    case MI_CHEATS: snprintf(buf, n, "CHEATS: %s", CHEAT_NAMES[o->cheats % 6]); break;
    case MI_MANUAL: snprintf(buf, n, "READ THE C64 INSTRUCTION MANUAL"); break;
    case MI_INTRO: snprintf(buf, n, "INTRO: %s", o->c64_intro == 1 ? "ORIGINAL SCREENS + NAME ENTRY" : o->c64_intro == 2 ? "TITLE PICTURE ONLY" : "OFF"); break;
    case MI_PRESET: snprintf(buf, n, "SOUND: %s", PRESET_NAMES[o->preset]); break;
    case MI_MUSIC: snprintf(buf, n, "  MUSIC DEVICE: %s", dev_name(o->music_dev, 0)); break;
    case MI_SFX: snprintf(buf, n, "  EFFECTS DEVICE: %s", dev_name(o->sfx_dev, 1)); break;
    case MI_A2SOUND: snprintf(buf, n, "SOUND: %s", o->a2_sound == 0 ? "APPLE SPEAKER (ORIGINAL)" : o->a2_sound == 1 ? "FM (ADLIB/SOUND BLASTER)" : o->a2_sound == 2 ? "GENERAL MIDI" : "C64 SID (MUSIC + EFFECTS FROM C64 VERSION)"); break;
    case MI_SID: snprintf(buf, n, "SID CHIP: %s", o->sid8580 ? "8580 (NEWER C64C)" : "6581 (ORIGINAL C64)"); break;
    case MI_MIDI: snprintf(buf, n, "MIDI PORT: %d %s", o->midi_port, plat_midi_count() > o->midi_port ? plat_midi_name(o->midi_port) : "(NONE FOUND)"); break;
    case MI_SCALE: snprintf(buf, n, "DISPLAY: %s", o->fullscreen ? "FULLSCREEN" : o->scale == 2 ? "WINDOW X2" : o->scale == 3 ? "WINDOW X3" : "WINDOW X4"); break;
    case MI_SCAN: snprintf(buf, n, "SCANLINES: %s", o->scanlines ? "ON" : "OFF"); break;
    case MI_MONITOR: snprintf(buf, n, "MONITOR: %s", o->a2_monitor == 0 ? "COLOUR" : o->a2_monitor == 1 ? "GREEN" : "WHITE"); break;
    case MI_REWIND: snprintf(buf, n, "REWIND: %s", o->rewind ? "ON (HOLD BACKSPACE / LT)" : "OFF"); break;
    case MI_FASTDISK: snprintf(buf, n, "FAST DISK LOADING: %s", o->fast_disk ? "ON" : "OFF"); break;
    case MI_VOLUME: snprintf(buf, n, "VOLUME: %d", o->volume); break;
    case MI_START: snprintf(buf, n, A.running_platform >= 0 ? ">> RESTART GAME <<" : ">> START GAME <<"); break;
    case MI_RESCAN: snprintf(buf, n, "RESCAN ROMS FOLDER"); break;
    case MI_QUIT: snprintf(buf, n, "QUIT"); break;
    }
}

static void change_item(int i, int dir) {
    options *o = &A.opt;
    switch (i) {
    case MI_VERSION: if (A.n_ver) o->version_idx = (o->version_idx + dir + A.n_ver) % A.n_ver; break;
    case MI_BOOT: o->skip_crack ^= 1; break;
    case MI_CHEATS: o->cheats = (o->cheats + dir + 6) % 6; apply_cheats(); break;
    case MI_INTRO: o->c64_intro = (o->c64_intro + dir + 3) % 3; break;
    case MI_PRESET: o->preset = (o->preset + dir + 5) % 5; o->music_dev = PRESET_DEV[o->preset][0]; o->sfx_dev = PRESET_DEV[o->preset][1]; break;
    case MI_MUSIC: { static const int c[] = {DEV_ORIGINAL, DEV_FM, DEV_MIDI, DEV_OFF}; int k = 0; while (k < 4 && c[k] != o->music_dev) k++; o->music_dev = c[(k + dir + 4) % 4]; o->preset = 5; } break;
    case MI_SFX: { static const int c[] = {DEV_ORIGINAL, DEV_FM, DEV_DIGI, DEV_OFF}; int k = 0; while (k < 4 && c[k] != o->sfx_dev) k++; o->sfx_dev = c[(k + dir + 4) % 4]; o->preset = 5; } break;
    case MI_A2SOUND: {
        int nopt = find_sid_source() >= 0 ? 4 : 3;
        o->a2_sound = (o->a2_sound + dir + nopt) % nopt;
        if (A.running_platform == 1) toast("SOUND CHANGE TAKES EFFECT ON RESTART");
    } break;
    case MI_SID: o->sid8580 ^= 1; break;
    case MI_MIDI: { int c = plat_midi_count(); if (c < 1) c = 1; o->midi_port = (o->midi_port + dir + c) % c; } break;
    case MI_SCALE: {
        int s = o->fullscreen ? 5 : o->scale;
        s += dir; if (s < 2) s = 5; if (s > 5) s = 2;
        if (s == 5) o->fullscreen = 1; else { o->fullscreen = 0; o->scale = s; }
        plat_set_fullscreen(o->fullscreen);
    } break;
    case MI_SCAN: o->scanlines ^= 1; break;
    case MI_MONITOR: o->a2_monitor = (o->a2_monitor + dir + 3) % 3; if (A.a) A.a->mono = o->a2_monitor; break;
    case MI_REWIND: o->rewind ^= 1; break;
    case MI_FASTDISK: o->fast_disk ^= 1; break;
    case MI_VOLUME: o->volume += dir; if (o->volume < 0) o->volume = 0; if (o->volume > 10) o->volume = 10; break;
    }
    if (A.running_platform >= 0) apply_sound();
    A.ini = A.opt;
    opt_save();
}

static void activate_item(int i) {
    switch (i) {
    case MI_RESUME: A.mode = MODE_GAME; break;
    case MI_START:
        if (A.n_ver && A.ver[A.opt.version_idx].playable) start_game(A.opt.version_idx);
        else toast("THIS VERSION CANNOT BE BOOTED");
        break;
    case MI_RESCAN: if (A.running_platform >= 0) stop_game(); rescan(); toast("ROMS FOLDER RESCANNED"); break;
    case MI_QUIT: A.quit = 1; break;
    case MI_MANUAL: open_manual(); break;
    default: change_item(i, 1); break;
    }
}

static void launcher_input(int key) {
    int dir = 0;
    if (key == AK_UP) dir = -1;
    if (key == AK_DOWN) dir = 1;
    if (dir) {
        for (int t = 0; t < MI_COUNT; t++) { A.menu_sel = (A.menu_sel + dir + MI_COUNT) % MI_COUNT; if (item_visible(A.menu_sel)) break; }
        return;
    }
    if (key == AK_LEFT) change_item(A.menu_sel, -1);
    else if (key == AK_RIGHT) change_item(A.menu_sel, 1);
    else if (key == AK_RETURN || key == AK_SPACE) activate_item(A.menu_sel);
    else if (key == AK_ESCAPE) { if (A.running_platform >= 0) A.mode = MODE_GAME; }
}

static void draw_launcher(void) {
    uint32_t *fb = A.ui;
    for (int i = 0; i < UI_W * UI_H; i++) { int y = i / UI_W; fb[i] = 0xff000000 | (uint32_t)((10 + y / 40) << 16) | (uint32_t)((8 + y / 50) << 8) | (uint32_t)(24 + y / 16); }
    draw_text(fb, UI_W, UI_H, 16, 10, "FORCE 7", 0xffffcc33, 4);
    draw_text(fb, UI_W, UI_H, 248, 14, "WINDOWS RECOMP", 0xffdddddd, 2);
    draw_text(fb, UI_W, UI_H, 248, 32, APP_VERSION " - C64 + APPLE IIE", 0xff8899bb, 1);
    fill(fb, UI_W, UI_H, 16, 48, UI_W - 32, 2, 0xffffcc33);
    int y = 58;
    if (!A.n_ver) {
        draw_text(fb, UI_W, UI_H, 16, y, "NO FORCE 7 MEDIA FOUND.", 0xffff6666, 2); y += 24;
        const char *lines[] = {"PUT YOUR OWN FORCE 7 FILES INTO THE 'ROMS' FOLDER", "NEXT TO FORCE7.EXE, OR DRAG AND DROP THEM ONTO", "THIS WINDOW. ZIPS ARE FINE (EVEN ZIPS IN ZIPS).", "",
                               "C64:      .T64 .D64 .PRG", "APPLE II: .WOZ .DSK .DO .PO .2MG", "", "EITHER OR BOTH CAN BE PRESENT; EACH IS EXTRACTED", "TO THE 'DATA' FOLDER ON FIRST SCAN."};
        for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++) { draw_text(fb, UI_W, UI_H, 24, y, lines[i], 0xffcccccc, 1); y += 12; }
        y += 10;
    } else {
        char b[128];
        snprintf(b, sizeof b, "FOUND %d VERSION%s IN ROMS/DATA:", A.n_ver, A.n_ver == 1 ? "" : "S");
        draw_text(fb, UI_W, UI_H, 16, y, b, 0xff99aacc, 1); y += 11;
        for (int i = 0; i < A.n_ver && i < 4; i++) {
            snprintf(b, sizeof b, "%c %s%s", i == A.opt.version_idx ? '>' : ' ', A.ver[i].label, A.ver[i].playable ? "" : " [NOT BOOTABLE]");
            draw_text(fb, UI_W, UI_H, 24, y, b, A.ver[i].playable ? 0xffbbbbbb : 0xff996666, 1); y += 10;
        }
        y += 8;
    }
    for (int i = 0; i < MI_COUNT; i++) {
        if (!item_visible(i)) continue;
        char b[128]; item_text(i, b, sizeof b);
        int sel = i == A.menu_sel;
        if (sel) fill(fb, UI_W, UI_H, 12, y - 2, UI_W - 24, 13, 0xff334477);
        draw_text(fb, UI_W, UI_H, 20, y, b, sel ? 0xffffffff : (i == MI_START ? 0xffffcc33 : 0xffaabbcc), 1);
        if (sel && i != MI_START && i != MI_RESUME && i != MI_RESCAN && i != MI_QUIT) draw_text(fb, UI_W, UI_H, UI_W - 64, y, "< >", 0xffffcc33, 1);
        y += 14;
    }
    if (A.n_ver && A.ver[A.opt.version_idx].known && A.ver[A.opt.version_idx].known->note) {
        draw_text(fb, UI_W, UI_H, 16, UI_H - 62, A.ver[A.opt.version_idx].known->note, 0xff8899aa, 1);
    }
    int plat = A.n_ver ? A.ver[A.opt.version_idx].platform : 0;
    const char *h1 = "UP/DOWN SELECT  LEFT/RIGHT CHANGE  ENTER OK  (PAD: DPAD + A)";
    const char *h2 = plat ? "GAME: STICK MOVE A/CTRL FIRE B/ALT GRENADE BACK/F1 CREW END/START PAUSE" : "GAME: ARROWS/STICK=JOY CTRL/A=FIRE F1=MENU F7=MUSIC END/START=PAUSE";
    const char *h3 = "F5 SAVE F8 LOAD F6 SLOT  BKSP REWIND  TAB FAST  F11 FULL  ESC MENU";
    draw_text(fb, UI_W, UI_H, 16, UI_H - 46, h1, 0xff667799, 1);
    draw_text(fb, UI_W, UI_H, 16, UI_H - 34, h2, 0xff667799, 1);
    draw_text(fb, UI_W, UI_H, 16, UI_H - 22, h3, 0xff667799, 1);
    if (A.toast_frames > 0) { fill(fb, UI_W, UI_H, 0, UI_H - 10, UI_W, 10, 0xff222244); draw_text(fb, UI_W, UI_H, 8, UI_H - 9, A.toast, 0xffffff66, 1); }
}

/* ---------------- game input ---------------- */
static const struct { int ak; int ck; } C64KEYS[] = {
    {AK_A, CK_A}, {AK_A + 1, CK_B}, {AK_A + 2, CK_C}, {AK_A + 3, CK_D}, {AK_A + 4, CK_E}, {AK_A + 5, CK_F}, {AK_A + 6, CK_G}, {AK_A + 7, CK_H},
    {AK_A + 8, CK_I}, {AK_A + 9, CK_J}, {AK_A + 10, CK_K}, {AK_A + 11, CK_L}, {AK_A + 12, CK_M}, {AK_A + 13, CK_N}, {AK_A + 14, CK_O}, {AK_A + 15, CK_P},
    {AK_A + 16, CK_Q}, {AK_A + 17, CK_R}, {AK_A + 18, CK_S}, {AK_A + 19, CK_T}, {AK_A + 20, CK_U}, {AK_A + 21, CK_V}, {AK_A + 22, CK_W}, {AK_A + 23, CK_X},
    {AK_A + 24, CK_Y}, {AK_A + 25, CK_Z}, {AK_0, CK_0}, {AK_0 + 1, CK_1}, {AK_0 + 2, CK_2}, {AK_0 + 3, CK_3}, {AK_0 + 4, CK_4}, {AK_0 + 5, CK_5},
    {AK_0 + 6, CK_6}, {AK_0 + 7, CK_7}, {AK_0 + 8, CK_8}, {AK_0 + 9, CK_9}, {AK_SPACE, CK_SPACE}, {AK_RETURN, CK_RETURN}, {AK_F1, CK_F1}, {AK_F3, CK_F3},
    {AK_F7, CK_F7}, {AK_END, CK_RUNSTOP}, {AK_PAUSE, CK_RUNSTOP}, {AK_LSHIFT, CK_LSHIFT}, {AK_RSHIFT, CK_RSHIFT}, {AK_DELETE, CK_DEL},
    {AK_COMMA, CK_COMMA}, {AK_PERIOD, CK_PERIOD}, {AK_SLASH, CK_SLASH}, {AK_SEMICOLON, CK_COLON}, {AK_QUOTE, CK_SEMI}, {AK_MINUS, CK_MINUS},
    {AK_EQUALS, CK_EQUAL}, {AK_LBRACKET, CK_AT}, {AK_RBRACKET, CK_ASTER}, {AK_HOME, CK_HOME}, {AK_BACKQUOTE, CK_LEFTARROW}, {AK_INSERT, CK_POUND}};

static void game_key(int key, int down) {
    if (A.running_platform == 0) {
        for (size_t i = 0; i < sizeof C64KEYS / sizeof C64KEYS[0]; i++) if (C64KEYS[i].ak == key) c64_key(A.c, C64KEYS[i].ck, down);
    } else if (A.running_platform == 1) {
        if (!down && A.a) a2_key_release(A.a);
        if (down && key == AK_RETURN) a2_key(A.a, 0x0d);
        if (down && (key == AK_ESCAPE || key == AK_END || key == AK_PAUSE)) a2_key(A.a, 0x1b);
        if (down && key == AK_DELETE) a2_key(A.a, 0x7f);
    }
}

static void update_game_inputs(void) {
    app_pad *p = &A.pad;
    int up = A.keys[AK_UP] || p->up || p->ly > 0.5f, down = A.keys[AK_DOWN] || p->down || p->ly < -0.5f;
    int left = A.keys[AK_LEFT] || p->left || p->lx < -0.5f, right = A.keys[AK_RIGHT] || p->right || p->lx > 0.5f;
    if (A.running_platform == 0) {
        int fire = A.keys[AK_LCTRL] || A.keys[AK_RCTRL] || A.keys[AK_LALT] || p->a || p->b;
        A.c->joy2 = (uint8_t)((up ? 1 : 0) | (down ? 2 : 0) | (left ? 4 : 0) | (right ? 8 : 0) | (fire ? 16 : 0));
        /* pad shortcuts for the C64 keys the game uses */
        if (p->x != A.pad_prev.x) c64_key(A.c, CK_SPACE, p->x);
        if (p->y != A.pad_prev.y) c64_key(A.c, CK_F7, p->y);
        if (p->back != A.pad_prev.back) c64_key(A.c, CK_F1, p->back);
        if (p->start != A.pad_prev.start) c64_key(A.c, CK_RUNSTOP, p->start);
    } else {
        apple2 *a = A.a;
        float ax = p->connected && (fabsf(p->lx) > 0.2f) ? p->lx : 0, ay = p->connected && (fabsf(p->ly) > 0.2f) ? -p->ly : 0;
        int px = 128 + (int)(ax * 127), py = 128 + (int)(ay * 127);
        if (left || p->left) px = 0; if (right || p->right) px = 255;
        if (up || p->up) py = 0; if (down || p->down) py = 255;
        if (px < 0) px = 0; if (px > 255) px = 255; if (py < 0) py = 0; if (py > 255) py = 255;
        a->paddle[0] = (uint8_t)px; a->paddle[1] = (uint8_t)py;
        /* crew select on the Apple is both joystick buttons together (the C64's F1) */
        int both = p->back || A.keys[AK_F1];
        int b0 = A.keys[AK_LCTRL] || A.keys[AK_RCTRL] || p->a || both, b1 = A.keys[AK_LALT] || A.keys[AK_RALT] || p->b || both;
        a->buttons = (uint8_t)((b0 ? 1 : 0) | (b1 ? 2 : 0));
        if (p->x && !A.pad_prev.x) a2_key(a, ' ');
        if (p->y && !A.pad_prev.y) a2_key(a, 0x0d);
        if (p->start && !A.pad_prev.start) a2_key(a, 0x1b);
        if ((!p->x && A.pad_prev.x) || (!p->y && A.pad_prev.y) || (!p->start && A.pad_prev.start)) a2_key_release(a);
    }
}

/* ---------------- public API ---------------- */
int app_init(const char *base, int argc, char **argv) {
    memset(&A, 0, sizeof A);
    snprintf(A.base, sizeof A.base, "%s", base);
    A.running_platform = -1; A.running_idx = -1;
    char d[300];
    snprintf(d, sizeof d, "%s/roms", base); plat_mkdir(d);
    snprintf(d, sizeof d, "%s/data", base); plat_mkdir(d);
    snprintf(d, sizeof d, "%s/saves", base); plat_mkdir(d);
    opt_defaults(&A.opt);
    opt_load();
    A.ini = A.opt;
    A.slot = 1;
    int autostart = -1;
    for (int i = 1; i < argc; i++) {
        const char *s = argv[i];
        while (*s == '-' || *s == '/') s++;
        if (ieq(s, "c64")) autostart = 0;
        else if (ieq(s, "apple") || ieq(s, "apple2") || ieq(s, "a2")) autostart = 1;
        else if (ieq(s, "original")) A.opt.skip_crack = 0;
        else if (ieq(s, "clean")) A.opt.skip_crack = 1;
        else if (ieq(s, "fullscreen")) A.opt.fullscreen = 1;
        else if (ieq(s, "window")) A.opt.fullscreen = 0;
        else if (ieq(s, "sid")) { A.opt.preset = 0; A.opt.music_dev = A.opt.sfx_dev = DEV_ORIGINAL; A.opt.a2_sound = 0; }
        else if (ieq(s, "adlib") || ieq(s, "fm")) { A.opt.preset = 1; A.opt.music_dev = DEV_FM; A.opt.sfx_dev = DEV_FM; A.opt.a2_sound = 1; }
        else if (ieq(s, "soundblaster") || ieq(s, "sb")) { A.opt.preset = 2; A.opt.music_dev = DEV_FM; A.opt.sfx_dev = DEV_DIGI; A.opt.a2_sound = 1; }
        else if (ieq(s, "midi")) { A.opt.preset = 3; A.opt.music_dev = DEV_MIDI; A.opt.sfx_dev = DEV_ORIGINAL; A.opt.a2_sound = 2; }
        else if (ieq(s, "midifm")) { A.opt.preset = 4; A.opt.music_dev = DEV_MIDI; A.opt.sfx_dev = DEV_FM; }
        else if (ieq(s, "c64sound")) A.opt.a2_sound = 3;
        else if (ieq(s, "8580")) A.opt.sid8580 = 1;
        else if (ieq(s, "6581")) A.opt.sid8580 = 0;
        else if (ieq(s, "ntsc")) A.opt.c64_ntsc = 1;
        else if (ieq(s, "pal")) A.opt.c64_ntsc = 0;
        else if (ieq(s, "scanlines")) A.opt.scanlines = 1;
        else if (ieq(s, "norewind")) A.opt.rewind = 0;
        else if (!strncmp(s, "midiport=", 9)) A.opt.midi_port = atoi(s + 9);
        else if (!strncmp(s, "scale=", 6)) A.opt.scale = atoi(s + 6);
    }
    rescan();
    A.mode = MODE_LAUNCHER;
    A.menu_sel = MI_START;
    if (autostart >= 0) {
        for (int i = 0; i < A.n_ver; i++) if (A.ver[i].platform == autostart && A.ver[i].playable) { A.opt.version_idx = i; start_game(i); break; }
    }
    return 0;
}

void app_shutdown(void) {
    stop_game();
    opt_save();
    plat_midi_close();
    if (A.logf) fclose(A.logf);
}

void app_drop_file(const char *path) {
    const char *nm = strrchr(path, '/'); const char *nm2 = strrchr(path, '\\');
    if (nm2 > nm) nm = nm2;
    nm = nm ? nm + 1 : path;
    char dst[600]; snprintf(dst, sizeof dst, "%s/roms/%s", A.base, nm);
    plat_copy_file(path, dst);
    int before = A.n_ver;
    if (A.running_platform < 0) rescan();
    else { size_t n; uint8_t *b = read_file(dst, &n); if (b) { scan_blob(dst, b, n, 0); free(b); } }
    char m[96]; snprintf(m, sizeof m, A.n_ver > before ? "ADDED %d NEW VERSION(S)" : "NO NEW FORCE 7 VERSION IN THAT FILE", A.n_ver - before); toast(m);
}

void app_key(int key, int down) {
    if (key <= 0 || key >= AK_COUNT) return;
    int was = A.keys[key];
    A.keys[key] = down;
    if (key == AK_F11 && down && !was) { A.opt.fullscreen ^= 1; A.ini.fullscreen = A.opt.fullscreen; plat_set_fullscreen(A.opt.fullscreen); opt_save(); return; }
    if (A.mode == MODE_LAUNCHER) { if (down) launcher_input(key); return; }
    if (A.mode == MODE_MANUAL) { if (down) manual_key(key); return; }
    if (A.mode == MODE_STATS) {
        if (down && !was && (key == AK_RETURN || key == AK_SPACE || key == AK_LCTRL || key == AK_RCTRL || key == AK_LALT)) stats_new_game();
        else if (down && !was && key == AK_ESCAPE) { A.mode = MODE_LAUNCHER; A.menu_sel = MI_START; }
        return;
    }
    if (A.mode == MODE_INTRO) {
        if (!down || was || key == AK_F11) return;
        if (A.intro_stage < 2) { loader_next(); return; }
        if (A.intro_stage == 2) {
            if (key == AK_RETURN) { while (A.name_len && A.player_name[A.name_len - 1] == ' ') A.player_name[--A.name_len] = 0; loader_next(); }
            else if ((key == AK_BACKSPACE || key == AK_DELETE) && A.name_len) A.player_name[--A.name_len] = 0;
            else if (key == AK_ESCAPE) { A.name_len = 0; A.player_name[0] = 0; loader_next(); }
            return;
        }
        A.intro_frames = 1 << 20;
        return;
    }
    if (A.mode != MODE_GAME) return;
    if (down && !was) {
        if (key == AK_ESCAPE && !(A.running_platform == 1 && A.keys[AK_LSHIFT])) { A.mode = MODE_LAUNCHER; A.menu_sel = MI_RESUME; snd_all_notes_off(&A.snd); return; }
        if (key == AK_F5) { save_state(); return; }
        if (key == AK_F8) { load_state(); return; }
        if (key == AK_F6) { A.slot = A.slot % 9 + 1; char m[32]; snprintf(m, sizeof m, "SAVE SLOT %d", A.slot); toast(m); return; }
    }
    if (key == AK_BACKSPACE || key == AK_TAB) return;
    game_key(key, down);
}

void app_char(int ch) {
    if (A.mode == MODE_INTRO) { loader_char(ch); return; }
    if (A.mode != MODE_GAME || A.running_platform != 1 || !A.a) return;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch >= 1 && ch < 0x7f) a2_key(A.a, (uint8_t)ch); /* includes Ctrl+letter control codes */
}

void app_pad_state(const app_pad *p) {
    A.pad_prev = A.pad;
    A.pad = *p;
    if (A.mode == MODE_LAUNCHER) {
        if (p->up && !A.pad_prev.up) launcher_input(AK_UP);
        if (p->down && !A.pad_prev.down) launcher_input(AK_DOWN);
        if (p->left && !A.pad_prev.left) launcher_input(AK_LEFT);
        if (p->right && !A.pad_prev.right) launcher_input(AK_RIGHT);
        if (p->a && !A.pad_prev.a) launcher_input(AK_RETURN);
        if (p->b && !A.pad_prev.b) launcher_input(AK_ESCAPE);
        return;
    }
    if (A.mode == MODE_STATS && ((p->a && !A.pad_prev.a) || (p->b && !A.pad_prev.b) || (p->start && !A.pad_prev.start))) { stats_new_game(); return; }
    if (A.mode == MODE_MANUAL) {
        if (p->up && !A.pad_prev.up) manual_key(AK_UP);
        if (p->down && !A.pad_prev.down) manual_key(AK_DOWN);
        if (p->left && !A.pad_prev.left) manual_key(AK_PGUP);
        if (p->right && !A.pad_prev.right) manual_key(AK_PGDN);
        if (p->b && !A.pad_prev.b) manual_key(AK_ESCAPE);
        return;
    }
    if (A.mode == MODE_INTRO && ((p->a && !A.pad_prev.a) || (p->b && !A.pad_prev.b) || (p->start && !A.pad_prev.start))) {
        if (A.intro_stage < 3) loader_next(); else A.intro_frames = 1 << 20;
    }
    if (A.mode == MODE_GAME) {
        if (p->lb && !A.pad_prev.lb) save_state();
        if (p->rb && !A.pad_prev.rb) load_state();
        if (p->rs && !A.pad_prev.rs) { A.mode = MODE_LAUNCHER; A.menu_sel = MI_RESUME; snd_all_notes_off(&A.snd); }
    }
}

static void compose_game_video(void) {
    static uint32_t buf[640 * 600];
    const uint32_t *src; int w, h;
    if (A.running_platform == 0) { src = A.c->fb; w = C64_FB_W; h = C64_FB_H; }
    else { src = A.a->fb; w = A2_FB_W; h = A2_FB_H; }
    int oh = h;
    if (A.opt.scanlines) {
        if (A.running_platform == 0) {
            oh = h * 2;
            for (int y = 0; y < h; y++) {
                memcpy(&buf[(y * 2) * w], &src[y * w], (size_t)w * 4);
                for (int x = 0; x < w; x++) { uint32_t p = src[y * w + x]; buf[(y * 2 + 1) * w + x] = 0xff000000 | ((p >> 1) & 0x7f7f7f); }
            }
        } else {
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint32_t p = src[y * w + x]; buf[y * w + x] = (y & 1) ? (0xff000000 | ((p >> 1) & 0x7f7f7f)) : p; }
        }
    } else memcpy(buf, src, (size_t)w * h * 4);
    int scale = w >= 560 ? 2 : 1;
    if (A.toast_frames > 0) { fill(buf, w, oh, 0, oh - 12 * scale, w, 12 * scale, 0xff202040); draw_text(buf, w, oh, 4, oh - 11 * scale, A.toast, 0xffffff66, scale); }
    if (A.rewinding) draw_text(buf, w, oh, w - 80 * scale, 4, "<< REWIND", 0xffff6666, scale);
    else if (A.fast_forward) draw_text(buf, w, oh, w - 72 * scale, 4, "FAST >>", 0xff66ff66, scale);
    A.out = buf; A.out_w = w; A.out_h = oh; A.out_aspect = 4.0f / 3.0f;
}

static void run_one_machine_frame(int produce_audio) {
    if (A.running_platform == 0) {
        A.c->sid.out_len = 0;
        uint64_t c0 = A.c->cpu.cycles;
        c64_run_frame(A.c);
        int d = (int)(A.c->cpu.cycles - A.last_sid_cycle);
        if (d > 0 && d < 100000) snd_clock(&A.snd, d);
        A.last_sid_cycle = A.c->cpu.cycles;
        (void)c0;
        if (produce_audio) { snd_mix(&A.snd, A.c->sid.out, A.c->sid.out_len); memcpy(A.audio, A.snd.mix, (size_t)A.snd.mix_len * sizeof(float)); A.audio_n = A.snd.mix_len; }
        else { A.snd.sid_music.out_len = A.snd.sid_sfx.out_len = A.snd.opl.out_len = 0; }
    } else {
        A.a->audio_len = 0;
        uint64_t fs = A.a->cpu.cycles;
        a2_run_frame(A.a);
        snd_apple_frame(&A.snd, fs, 17030);
        if (A.side.ok && A.side_live) {
            /* C64 sound: keep the C64 tempo (50 Hz ticks) whatever the Apple frame rate */
            int n = A.a->audio_len;
            static float sb[8192];
            if (n > 8192) n = 8192;
            if (produce_audio) {
                sidecar_render(&A.side, sb, n); float g = A.opt.volume / 8.0f; for (int i = 0; i < n; i++) { float v = sb[i] * g; A.audio[i] = v > 1 ? 1 : v < -1 ? -1 : v; } A.audio_n = n; }
        } else if (produce_audio) { snd_mix(&A.snd, A.a->audio, A.a->audio_len); memcpy(A.audio, A.snd.mix, (size_t)A.snd.mix_len * sizeof(float)); A.audio_n = A.snd.mix_len; }
    }
}

void app_frame(void) {
    A.audio_n = 0;
    if (A.toast_frames > 0) A.toast_frames--;
    if (A.mode == MODE_MANUAL) {
        draw_manual();
        A.out = A.ui; A.out_w = UI_W; A.out_h = UI_H; A.out_aspect = 4.0f / 3.0f;
        A.audio_n = AUDIO_RATE / 60; memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
        return;
    }
    if (A.mode == MODE_STATS) {
        A.intro_frames++;
        draw_stats();
        A.audio_n = AUDIO_RATE / 50; memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
        return;
    }
    if (A.mode == MODE_LAUNCHER || A.running_platform < 0) {
        if (A.mode != MODE_LAUNCHER) A.mode = MODE_LAUNCHER;
        draw_launcher();
        A.out = A.ui; A.out_w = UI_W; A.out_h = UI_H; A.out_aspect = 4.0f / 3.0f;
        /* keep audio device fed with silence */
        A.audio_n = AUDIO_RATE / 60; memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
        return;
    }
    if (A.mode == MODE_INTRO && A.intro_stage < 3) {
        static uint32_t lb[C64_FB_W * C64_FB_H];
        A.intro_frames++;
        if (A.intro) { A.intro->sid.out_len = 0; c64_run_frame(A.intro); } /* title picture unpacks in the meantime */
        if (A.intro_stage < 2 && A.intro_frames > (A.intro_stage ? 250 : 200)) loader_next();
        if (A.mode == MODE_INTRO && A.intro_stage < 3) {
            draw_loader_screen(lb);
            A.out = lb; A.out_w = C64_FB_W; A.out_h = C64_FB_H; A.out_aspect = 4.0f / 3.0f;
            A.audio_n = AUDIO_RATE / 50; memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
            return;
        }
    }
    if (A.mode == MODE_INTRO) {
        /* title picture on screen while the game unpacks behind it (like the original loader) */
        A.intro->sid.out_len = 0;
        c64_run_frame(A.intro);
        A.intro_frames++;
        for (int i = 0; i < 24 && !A.intro_boot_done; i++) {
            run_one_machine_frame(0);
            if (A.c->watch_hit || ++A.booting_frames > 3000) A.intro_boot_done = 1;
        }
        if (A.intro_frames >= 350 && A.intro_boot_done) { /* ~7 s, or any key / fire */
            free(A.intro); A.intro = NULL;
    sidecar_free(&A.side);
            A.mode = MODE_GAME;
        } else if (A.intro_frames >= (1 << 20) && !A.intro_boot_done) {
            free(A.intro); A.intro = NULL;
    sidecar_free(&A.side);
            A.mode = MODE_BOOTING; /* skipped before unpacking finished */
        }
        if (A.intro) {
            const uint32_t *src = A.intro->fb;
            static uint32_t ib[C64_FB_W * C64_FB_H];
            memcpy(ib, src, sizeof ib);
            A.out = ib; A.out_w = C64_FB_W; A.out_h = C64_FB_H; A.out_aspect = 4.0f / 3.0f;
        }
        A.audio_n = AUDIO_RATE / 50; memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
        return;
    }
    if (A.mode == MODE_BOOTING) {
        /* clean boot: run the decruncher at full speed until the game's entry point */
        for (int i = 0; i < 120 && A.mode == MODE_BOOTING; i++) {
            run_one_machine_frame(0);
            A.booting_frames++;
            if (A.c->watch_hit || A.booting_frames > 3000) { A.mode = MODE_GAME; app_log("clean boot reached game entry"); }
        }
        draw_launcher();
        fill(A.ui, UI_W, UI_H, 140, 170, 360, 50, 0xff101030);
        draw_text(A.ui, UI_W, UI_H, 172, 188, "PREPARING GAME...", 0xffffcc33, 2);
        A.out = A.ui; A.out_w = UI_W; A.out_h = UI_H; A.out_aspect = 4.0f / 3.0f;
        A.audio_n = AUDIO_RATE / 50; memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
        return;
    }
    update_game_inputs();
    /* rewind */
    A.rewinding = A.opt.rewind && (A.keys[AK_BACKSPACE] || A.pad.lt > 0.5f);
    A.fast_forward = A.keys[AK_TAB] || A.pad.rt > 0.5f;
    if (A.rewinding) {
        /* step back three recorded frames, then run one to redraw: net two frames back per display frame */
        int ok = 0;
        for (int k = 0; k < 3; k++) if (rewind_pop(&A.rw, A.state_tmp)) ok = 1;
        if (ok) {
            midi_out_fn mf = A.snd.midi;
            restore(A.state_tmp);
            A.snd.midi = NULL;
            run_one_machine_frame(0);
            A.snd.midi = mf;
        }
        A.audio_n = (int)(AUDIO_RATE / app_frame_rate()); memset(A.audio, 0, (size_t)A.audio_n * sizeof(float));
        compose_game_video();
        return;
    }
    int frames = A.fast_forward ? 4 : 1;
    /* fast disk: run unthrottled while the Apple drive motor spins */
    /* the game leaves the drive motor on during play, so only turbo while the disk is actually being read */
    if (A.running_platform == 1 && A.opt.fast_disk && A.a->disk.motor && A.a->disk.reads_last > 50) frames = 12;
    for (int f = 0; f < frames; f++) {
        int last = f == frames - 1;
        run_one_machine_frame(last);
        if (A.opt.rewind && A.rw.ring && (last || frames <= 4)) { capture(A.state_tmp); rewind_push(&A.rw, A.state_tmp); }
        /* end of game, as the C64 manual describes: all crew lost, or every plant level cleared */
        if (fp_game() && A.game_entered) {
            A.entry_frames++;
            if (A.end_timer == -1) { enter_stats(); break; }
            if (A.entry_frames == 100 && !A.humans_captured) { /* per-level humans as the new game set them up */
                for (int i = 0; i < 6; i++) A.humans_initial[i] = (i == A.c->ram[0x62]) ? A.c->ram[0x56] : A.c->ram[0x1542 + i];
                A.humans_captured = 1;
            }
            if (A.entry_frames > 200 && A.humans_captured) {
                fp_read_stats();
                if (getenv("F7DEBUG") && A.entry_frames % 100 == 0) { char m[128]; snprintf(m, sizeof m, "dbg entry %d alive %02x saved %d/%d $1c=%d $58=%d $62=%d $56=%d tbl %d %d %d %d %d %d c39=%d", A.entry_frames, A.stats.alive_mask, A.stats.saved, A.stats.total, A.c->ram[0x1c], A.c->ram[0x58], A.c->ram[0x62], A.c->ram[0x56], A.c->ram[0x1542], A.c->ram[0x1543], A.c->ram[0x1544], A.c->ram[0x1545], A.c->ram[0x1546], A.c->ram[0x1547], A.c->ram[0xc39]); app_log(m); }
                int over = A.stats.alive_mask == 0 || (A.stats.saved >= A.stats.total && A.stats.alive_mask);
                if (over) { if (++A.end_timer >= 150) { enter_stats(); break; } }
                else A.end_timer = 0;
            }
        }
    }
    if (A.mode == MODE_STATS) { draw_stats(); return; }
    compose_game_video();
}

const uint32_t *app_video(int *w, int *h, float *aspect) { *w = A.out_w; *h = A.out_h; *aspect = A.out_aspect; return A.out; }
const float *app_audio(int *n) { *n = A.audio_n; return A.audio; }
double app_frame_rate(void) {
    if (A.mode == MODE_GAME && A.running_platform == 0) return A.opt.c64_ntsc ? 1022727.0 / (65 * 263) : 985248.0 / 19656.0;
    if (A.mode == MODE_GAME && A.running_platform == 1) return 1020484.0 / 17030.0;
    return 60.0;
}
int app_wants_quit(void) { return A.quit; }
int app_audio_rate(void) { return AUDIO_RATE; }
int app_fullscreen_pref(void) { return A.opt.fullscreen; }
int app_window_scale(void) { return A.opt.scale; }

/* test hook used by the headless harness */
void app_debug_poke(uint16_t a, uint8_t v) { if (A.c) A.c->ram[a] = v; }
void app_debug_pc(uint16_t pc) { if (A.c) A.c->cpu.pc = pc; }
