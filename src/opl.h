/* OPL2 (YM3812 / AdLib / Sound Blaster FM) synthesizer - original implementation.
 * Register-level interface: the game-sound translators program it exactly like DOS games program an AdLib. */
#ifndef OPL_H
#define OPL_H
#include <stdint.h>

typedef struct {
    double phase, inc;
    double env_db;          /* attenuation in dB (0 loud .. 96 silent) */
    int stage;              /* 0 attack 1 decay 2 sustain 3 release 4 off */
    double out1, out2;      /* last outputs (feedback) */
    uint8_t r20, r40, r60, r80, re0;
} opl_op;

typedef struct {
    uint8_t reg[256];
    opl_op op[18];
    double rate;
    double tremolo_phase, vibrato_phase;
    float *out; int out_cap, out_len;
    double frac, cyc_per_sample;     /* when clocked from a CPU clock */
    double gain;
} opl_chip;

void opl_init(opl_chip *o, double out_rate, double cpu_clock);
void opl_write(opl_chip *o, int reg, uint8_t v);
void opl_clock(opl_chip *o, int cpu_cycles);  /* produce samples in sync with an emulated CPU */
void opl_render(opl_chip *o, float *dst, int n); /* produce n samples directly */
void opl_reset(opl_chip *o);

/* helpers for translators */
void opl_set_patch(opl_chip *o, int ch, const uint8_t patch[11]); /* mod20,car20,mod40,car40,mod60,car60,mod80,car80,mode0,care0,c0 */
void opl_note(opl_chip *o, int ch, double hz, int key_on);
#endif
