#include "opl.h"
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <string.h>
#include <stdlib.h>

static const int slot_of_ch[9] = {0, 1, 2, 6, 7, 8, 12, 13, 14};     /* operator index of modulator */
static const int reg_off[18] = {0, 1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 16, 17, 18, 19, 20, 21};
static const double mult_tab[16] = {0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15};
/* time (ms) for a full attack / a 96 dB decay at rate 1..15 (rate 0 = never) */
static const double attack_ms[16] = {0, 2826, 1413, 706, 353, 176, 88, 44, 22, 11, 5.5, 2.8, 1.4, 0.7, 0.35, 0.0};
static const double decay_ms[16] = {0, 39280, 19640, 9820, 4910, 2455, 1227, 614, 307, 153, 77, 38, 19, 9.6, 4.8, 2.4};

static int op_index_for_reg(int lo) { for (int i = 0; i < 18; i++) if (reg_off[i] == lo) return i; return -1; }

void opl_reset(opl_chip *o) {
    memset(o->reg, 0, sizeof o->reg);
    memset(o->op, 0, sizeof o->op);
    for (int i = 0; i < 18; i++) { o->op[i].env_db = 96; o->op[i].stage = 4; }
}

void opl_init(opl_chip *o, double out_rate, double cpu_clock) {
    float *b = o->out; int cap = o->out_cap;
    memset(o, 0, sizeof *o);
    o->out = b; o->out_cap = cap;
    if (!o->out) { o->out_cap = 16384; o->out = (float *)calloc((size_t)o->out_cap, sizeof(float)); }
    o->rate = out_rate;
    o->cyc_per_sample = cpu_clock > 0 ? cpu_clock / out_rate : 0;
    o->gain = 0.30;
    opl_reset(o);
}

static void update_inc(opl_chip *o, int ch) {
    int fnum = o->reg[0xa0 + ch] | ((o->reg[0xb0 + ch] & 3) << 8);
    int block = (o->reg[0xb0 + ch] >> 2) & 7;
    double hz = fnum * 49716.0 / (double)(1 << (20 - block));
    for (int k = 0; k < 2; k++) {
        opl_op *op = &o->op[slot_of_ch[ch] + k * 3];
        op->inc = hz * mult_tab[op->r20 & 15] / o->rate;
    }
}

static void key(opl_chip *o, int ch, int on) {
    for (int k = 0; k < 2; k++) {
        opl_op *op = &o->op[slot_of_ch[ch] + k * 3];
        if (on) { op->stage = 0; op->phase = 0; }
        else if (op->stage != 4) op->stage = 3;
    }
}

void opl_write(opl_chip *o, int reg, uint8_t v) {
    reg &= 0xff;
    uint8_t old = o->reg[reg];
    o->reg[reg] = v;
    int hi = reg & 0xe0, lo = reg & 0x1f;
    if (hi == 0x20 || hi == 0x40 || hi == 0x60 || hi == 0x80 || hi == 0xe0) {
        int i = op_index_for_reg(lo);
        if (i < 0) return;
        opl_op *op = &o->op[i];
        if (hi == 0x20) op->r20 = v; else if (hi == 0x40) op->r40 = v; else if (hi == 0x60) op->r60 = v; else if (hi == 0x80) op->r80 = v; else op->re0 = v;
        for (int ch = 0; ch < 9; ch++) if (slot_of_ch[ch] == i || slot_of_ch[ch] + 3 == i) update_inc(o, ch);
        return;
    }
    if (reg >= 0xa0 && reg <= 0xa8) { update_inc(o, reg - 0xa0); return; }
    if (reg >= 0xb0 && reg <= 0xb8) {
        int ch = reg - 0xb0;
        update_inc(o, ch);
        if ((v & 0x20) && !(old & 0x20)) key(o, ch, 1);
        else if (!(v & 0x20) && (old & 0x20)) key(o, ch, 0);
    }
}

static inline double wave(int w, double ph) {
    ph -= floor(ph);
    double s = sin(ph * 2 * M_PI);
    switch (w & 3) {
    case 0: return s;
    case 1: return s > 0 ? s : 0;
    case 2: return fabs(s);
    default: return (ph < 0.25 || (ph >= 0.5 && ph < 0.75)) ? fabs(s) : 0;
    }
}

static inline void env_step(opl_chip *o, opl_op *op) {
    double dt = 1000.0 / o->rate; /* ms per sample */
    int ar = op->r60 >> 4, dr = op->r60 & 15, sl = op->r80 >> 4, rr = op->r80 & 15;
    double sl_db = sl == 15 ? 93 : sl * 3.0;
    switch (op->stage) {
    case 0:
        if (ar == 15) op->env_db = 0;
        else if (ar == 0) break;
        else op->env_db -= (96.0 / attack_ms[ar]) * dt * (1 + op->env_db / 24.0); /* exponential-ish attack */
        if (op->env_db <= 0) { op->env_db = 0; op->stage = 1; }
        break;
    case 1:
        if (dr) op->env_db += 96.0 / decay_ms[dr] * dt;
        if (op->env_db >= sl_db) { op->env_db = sl_db; op->stage = (op->r20 & 0x20) ? 2 : 3; }
        break;
    case 2: break;
    case 3:
        if (rr) op->env_db += 96.0 / decay_ms[rr] * dt;
        if (op->env_db >= 96) { op->env_db = 96; op->stage = 4; }
        break;
    default: op->env_db = 96; break;
    }
}

static inline double op_level(opl_chip *o, opl_op *op, double trem_db) {
    double att = op->env_db + (op->r40 & 63) * 0.75 + ((op->r20 & 0x80) ? trem_db : 0);
    if (att >= 96) return 0;
    return pow(10.0, -att / 20.0);
}

static float sample(opl_chip *o) {
    int wsel = (o->reg[1] & 0x20) != 0;
    double depth_am = (o->reg[0xbd] & 0x80) ? 4.8 : 1.0;
    double trem_db = depth_am * 0.5 * (1 + sin(o->tremolo_phase * 2 * M_PI));
    double vib = 1.0 + ((o->reg[0xbd] & 0x40) ? 0.0081 : 0.0041) * sin(o->vibrato_phase * 2 * M_PI);
    o->tremolo_phase += 3.7 / o->rate; if (o->tremolo_phase > 1) o->tremolo_phase -= 1;
    o->vibrato_phase += 6.1 / o->rate; if (o->vibrato_phase > 1) o->vibrato_phase -= 1;
    double mix = 0;
    for (int ch = 0; ch < 9; ch++) {
        opl_op *m = &o->op[slot_of_ch[ch]], *c = &o->op[slot_of_ch[ch] + 3];
        env_step(o, m); env_step(o, c);
        if (m->stage == 4 && c->stage == 4) continue;
        uint8_t c0 = o->reg[0xc0 + ch];
        int fb = (c0 >> 1) & 7, conn = c0 & 1;
        double fbmod = fb ? (m->out1 + m->out2) * 0.5 * M_PI * pow(2.0, fb - 6) : 0;
        double ml = op_level(o, m, trem_db);
        double mo = wave(wsel ? m->re0 : 0, m->phase + fbmod / (2 * M_PI)) * ml;
        m->out2 = m->out1; m->out1 = mo;
        double cl = op_level(o, c, trem_db);
        double co = conn ? wave(wsel ? c->re0 : 0, c->phase) * cl + mo
                         : wave(wsel ? c->re0 : 0, c->phase + mo * 2.0) * cl;
        mix += co;
        double vm = (m->r20 & 0x40) ? vib : 1.0, vc = (c->r20 & 0x40) ? vib : 1.0;
        m->phase += m->inc * vm; if (m->phase > 1e6) m->phase -= floor(m->phase);
        c->phase += c->inc * vc; if (c->phase > 1e6) c->phase -= floor(c->phase);
    }
    double y = mix * o->gain;
    if (y > 1) y = 1; if (y < -1) y = -1;
    return (float)y;
}

void opl_render(opl_chip *o, float *dst, int n) { for (int i = 0; i < n; i++) dst[i] = sample(o); }

void opl_clock(opl_chip *o, int cycles) {
    o->frac += cycles;
    while (o->frac >= o->cyc_per_sample) {
        o->frac -= o->cyc_per_sample;
        float s = sample(o);
        if (o->out_len < o->out_cap) o->out[o->out_len++] = s;
    }
}

void opl_set_patch(opl_chip *o, int ch, const uint8_t p[11]) {
    int m = reg_off[slot_of_ch[ch]], c = reg_off[slot_of_ch[ch] + 3];
    opl_write(o, 0x20 + m, p[0]); opl_write(o, 0x20 + c, p[1]);
    opl_write(o, 0x40 + m, p[2]); opl_write(o, 0x40 + c, p[3]);
    opl_write(o, 0x60 + m, p[4]); opl_write(o, 0x60 + c, p[5]);
    opl_write(o, 0x80 + m, p[6]); opl_write(o, 0x80 + c, p[7]);
    opl_write(o, 0xe0 + m, p[8]); opl_write(o, 0xe0 + c, p[9]);
    opl_write(o, 0xc0 + ch, p[10]);
}

void opl_note(opl_chip *o, int ch, double hz, int key_on) {
    int block = 0;
    double f = hz * (double)(1 << 20) / 49716.0;
    while (f >= 1024 && block < 7) { f /= 2; block++; }
    int fnum = (int)(f + 0.5);
    if (fnum > 1023) fnum = 1023;
    if (fnum < 0) fnum = 0;
    opl_write(o, 0xa0 + ch, (uint8_t)fnum);
    opl_write(o, 0xb0 + ch, (uint8_t)((key_on ? 0x20 : 0) | (block << 2) | (fnum >> 8)));
}
