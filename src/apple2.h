/* Apple IIe (128K) runtime for the Force 7 recomp.
 * No Apple ROMs are used: the Monitor/boot-PROM entry points the game calls are implemented natively (HLE). */
#ifndef APPLE2_H
#define APPLE2_H
#include <stdint.h>
#include <stddef.h>
#include "cpu6502.h"

#define A2_FB_W 560
#define A2_FB_H 384
#define A2_TRACK_NIBS 6400

typedef struct {
    uint8_t dsk[143360];          /* DOS-order image */
    uint8_t nib[35][A2_TRACK_NIBS];
    uint8_t track_dirty[35];
    int phase;                    /* half-track position 0..69*2 */
    uint8_t phases;               /* magnet states */
    int pos;                      /* nibble position */
    uint8_t motor, q6, q7, latch, drive;
    uint8_t write_protect;
    /* WOZ (bit-level) mode */
    uint8_t is_woz;
    uint8_t sreg, full_val;       /* read shift register; last complete nibble */
    uint64_t full_until;          /* full_val stays visible until this cycle */
    uint64_t last_bit_abs;        /* absolute bit index processed so far */
    uint32_t rng;
    uint8_t dirty;                /* image changed (saves) */
    uint64_t last_read_cycle;
    uint64_t motor_off_at;
    uint32_t reads_frame, reads_last; /* data-latch reads this/last frame (fast-disk detection) */
} a2_disk;

typedef struct {
    uint8_t *bits[160];           /* per quarter track (from TMAP), NULL = unformatted */
    uint32_t nbits[160];
    uint8_t *blob;
} a2_woz;

typedef struct apple2 {
    cpu6502 cpu;
    /* version patches: when PC reaches bp_from[i], continue at bp_to[i] (crack-intro skips etc.) */
    uint16_t bp_from[8], bp_to[8]; int n_bp;
    uint16_t watch_pc; int watch_hit;      /* set when PC == watch_pc (game entry detection) */
    /* execution hooks (sound-event mapping): hook_fn(user, idx) when PC == hook_pc[idx] */
    uint16_t hook_pc[32]; int n_hook;
    void (*hook_fn)(void *user, int idx); void *hook_user;
    void (*trace_fn)(void *user, uint16_t pc); /* debug: every instruction */
    uint8_t main[65536], aux[65536];
    uint8_t lc_bank1[2][4096];    /* $D000 bank 1 for main/aux */
    /* soft switches */
    uint8_t store80, ramrd, ramwrt, altzp, intcxrom, slotc3rom, col80, altchar;
    uint8_t text, mixed, page2, hires, dhires, ioudis;
    uint8_t lc_read, lc_write, lc_bank2, lc_prewrite;
    uint8_t key, key_down;        /* $C000 latch (bit7 = strobe) */
    uint8_t buttons;              /* bit0..2 */
    uint8_t paddle[4];            /* 0..255 */
    uint64_t paddle_trigger;
    uint8_t speaker;
    a2_disk disk;
    uint64_t frame;
    int line_cycle;
    uint16_t unknown_calls[64]; int n_unknown;
    /* speaker toggle log for this frame (cycle offsets within the frame) */
    uint32_t spk_toggles[4096]; int n_spk;
    uint64_t frame_start_cycle;
    float *audio; int audio_cap, audio_len;
    double audio_rate, spk_level, spk_lp, audio_frac, spk_hp, spk_prev;
    int mono;
    int trace;                     /* 0 colour, 1 green, 2 white */
    void (*log)(const char *msg);
    void (*speaker_hook)(void *user, uint64_t cycle);
    void *speaker_hook_user;
    a2_woz *woz;                  /* not part of state: read-only disk image */
    uint32_t fb[A2_FB_W * A2_FB_H]; /* must stay last: not part of save states */
} apple2;

void a2_init(apple2 *m, double audio_rate);
void a2_insert_disk(apple2 *m, const uint8_t *dsk143360);
int a2_insert_woz(apple2 *m, const uint8_t *woz, size_t len); /* 0 ok */
void a2_boot(apple2 *m);
void a2_run_frame(apple2 *m);
void a2_key(apple2 *m, uint8_t ascii);    /* press a key (sets strobe) */
void a2_key_release(apple2 *m);
size_t a2_state_size(void);
void a2_save_state(const apple2 *m, uint8_t *buf);
void a2_load_state(apple2 *m, const uint8_t *buf);
void a2_flush_disk(apple2 *m);           /* decode written nibbles back into m->disk.dsk */
#endif
