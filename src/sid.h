/* MOS 6581/8580 SID emulation (original implementation).
 * Clocked per CPU cycle internally, box-filtered down to the output rate. */
#ifndef SID_H
#define SID_H
#include <stdint.h>

typedef struct {
    uint32_t acc, freq, noise;
    uint16_t pw;
    uint8_t ctrl, ad, sr;
    uint8_t env, state;      /* state: 0 attack 1 decay/sustain 2 release */
    uint16_t rate_cnt, exp_cnt;
    uint8_t msb_prev;
    uint8_t hold_zero;
} sid_voice;

typedef struct {
    sid_voice v[3];
    uint8_t reg[32];
    uint16_t fc;
    uint8_t res_filt, mode_vol;
    double bp, lp;           /* filter state */
    double clock_hz, rate_hz, cyc_per_sample, frac;
    double acc_out; int acc_n;
    int model8580;
    float *out; int out_cap, out_len;  /* produced samples (mono, -1..1) */
    double dc;                /* DC blocker state */
    double dc_prev_in;
    uint8_t mute_mask;        /* bit n mutes voice n (for FM/MIDI replacement) */
} sid_chip;

void sid_init(sid_chip *s, double clock_hz, double rate_hz, int model8580);
void sid_reset(sid_chip *s);
void sid_write(sid_chip *s, int reg, uint8_t v);
uint8_t sid_read(sid_chip *s, int reg);
void sid_clock(sid_chip *s, int cycles);   /* advance and produce samples into s->out */
#endif
