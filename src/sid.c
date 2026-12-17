#include "sid.h"
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <string.h>
#include <stdlib.h>

static const uint16_t rate_period[16] = {9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251};
static const uint8_t sustain_lvl[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};

void sid_reset(sid_chip *s) {
    memset(s->v, 0, sizeof s->v);
    memset(s->reg, 0, sizeof s->reg);
    for (int i = 0; i < 3; i++) { s->v[i].noise = 0x7ffff8; s->v[i].state = 2; s->v[i].hold_zero = 1; }
    s->fc = 0; s->res_filt = 0; s->mode_vol = 0; s->bp = s->lp = 0;
    s->frac = 0; s->acc_out = 0; s->acc_n = 0; s->dc = 0; s->dc_prev_in = 0;
}

void sid_init(sid_chip *s, double clock_hz, double rate_hz, int model8580) {
    float *o = s->out; int cap = s->out_cap;
    memset(s, 0, sizeof *s);
    s->out = o; s->out_cap = cap;
    s->clock_hz = clock_hz; s->rate_hz = rate_hz; s->cyc_per_sample = clock_hz / rate_hz;
    s->model8580 = model8580;
    if (!s->out) { s->out_cap = 16384; s->out = (float *)calloc((size_t)s->out_cap, sizeof(float)); }
    sid_reset(s);
}

void sid_write(sid_chip *s, int reg, uint8_t v) {
    reg &= 31;
    s->reg[reg] = v;
    if (reg < 21) {
        sid_voice *vc = &s->v[reg / 7];
        switch (reg % 7) {
        case 0: vc->freq = (vc->freq & 0xff00) | v; break;
        case 1: vc->freq = (vc->freq & 0x00ff) | ((uint32_t)v << 8); break;
        case 2: vc->pw = (uint16_t)((vc->pw & 0xf00) | v); break;
        case 3: vc->pw = (uint16_t)((vc->pw & 0x0ff) | ((v & 15) << 8)); break;
        case 4: {
            uint8_t old = vc->ctrl;
            if ((v & 1) && !(old & 1)) { vc->state = 0; vc->hold_zero = 0; }
            else if (!(v & 1) && (old & 1)) vc->state = 2;
            if (v & 8) { vc->acc = 0; vc->noise = 0x7ffff8; }
            vc->ctrl = v;
        } break;
        case 5: vc->ad = v; break;
        case 6: vc->sr = v; break;
        }
    } else if (reg == 21) s->fc = (uint16_t)((s->fc & 0x7f8) | (v & 7));
    else if (reg == 22) s->fc = (uint16_t)((s->fc & 7) | (v << 3));
    else if (reg == 23) s->res_filt = v;
    else if (reg == 24) s->mode_vol = v;
}

uint8_t sid_read(sid_chip *s, int reg) {
    reg &= 31;
    if (reg == 27) { /* osc3 */
        sid_voice *v = &s->v[2];
        uint8_t w = v->ctrl >> 4;
        if (w == 8) { uint32_t n = v->noise; return (uint8_t)(((n >> 15) & 0x80) | ((n >> 14) & 0x40) | ((n >> 11) & 0x20) | ((n >> 9) & 0x10) | ((n >> 8) & 0x08) | ((n >> 5) & 0x04) | ((n >> 3) & 0x02) | ((n >> 2) & 0x01)); }
        if (w == 2) return (uint8_t)(v->acc >> 16);
        if (w == 4) return (v->acc >> 12) >= v->pw ? 0xff : 0;
        if (w == 1) { uint32_t t = v->acc ^ ((v->acc & 0x800000) ? 0xffffff : 0); return (uint8_t)(t >> 15); }
        return (uint8_t)(v->acc >> 16);
    }
    if (reg == 28) return s->v[2].env;
    if (reg == 25 || reg == 26) return 0xff; /* paddles: none */
    return 0;
}

static inline int voice_wave(sid_chip *s, int i) {
    sid_voice *v = &s->v[i];
    uint8_t w = v->ctrl >> 4;
    uint32_t acc = v->acc;
    int tri, saw, pul, noi, out;
    if (!w) return 0x800; /* silent, centred */
    uint32_t m = acc;
    if (v->ctrl & 4) m ^= s->v[(i + 2) % 3].acc & 0x800000; /* ring mod */
    tri = (int)(((m & 0x800000) ? ~acc : acc) >> 11) & 0xfff;
    saw = (int)(acc >> 12);
    pul = (int)((acc >> 12) >= v->pw ? 0xfff : 0);
    uint32_t n = v->noise;
    noi = (int)((((n >> 20) & 1) << 11) | (((n >> 18) & 1) << 10) | (((n >> 14) & 1) << 9) | (((n >> 11) & 1) << 8) |
                (((n >> 9) & 1) << 7) | (((n >> 5) & 1) << 6) | (((n >> 2) & 1) << 5) | ((n & 1) << 4));
    switch (w) {
    case 1: out = tri; break;
    case 2: out = saw; break;
    case 4: out = pul; break;
    case 8: out = noi; break;
    case 3: out = tri & saw & (saw >> 1); break;            /* approximations of combined waves */
    case 5: out = tri & pul; break;
    case 6: out = saw & pul & (saw << 1); break;
    case 7: out = tri & saw & pul & (saw >> 1); break;
    default: out = 0; break;
    }
    return out & 0xfff;
}

static inline void env_clock(sid_voice *v, int cyc) {
    while (cyc > 0) {
        uint16_t period;
        if (v->state == 0) period = rate_period[v->ad >> 4];
        else if (v->state == 1) period = rate_period[v->ad & 15];
        else period = rate_period[v->sr & 15];
        int need = (int)period - v->rate_cnt;
        if (need > cyc) { v->rate_cnt = (uint16_t)(v->rate_cnt + cyc); return; }
        cyc -= need; v->rate_cnt = 0;
        if (v->state == 0) {
            v->exp_cnt = 0;
            if (v->env == 0xff) { v->state = 1; continue; }
            v->env++;
            if (v->env == 0xff) v->state = 1;
            continue;
        }
        if (v->hold_zero) continue;
        /* exponential divider for decay/release */
        int div = v->env >= 93 ? 1 : v->env >= 54 ? 2 : v->env >= 26 ? 4 : v->env >= 14 ? 8 : v->env >= 6 ? 16 : 30;
        if (++v->exp_cnt < div) continue;
        v->exp_cnt = 0;
        if (v->state == 1) {
            if (v->env != sustain_lvl[v->sr >> 4]) v->env--;
        } else {
            if (v->env) v->env--;
        }
        if (v->env == 0) v->hold_zero = 1;
    }
}

void sid_clock(sid_chip *s, int cycles) {
    const int STEP = 4;
    int vol = s->mode_vol & 15;
    double w = 2.0 * sin(M_PI * (s->model8580 ? (30.0 + s->fc * 5.8) : (220.0 + 11000.0 * pow(s->fc / 2047.0, 1.35))) / (s->clock_hz / STEP));
    if (w > 1.2) w = 1.2;
    double damp = 1.4 - (s->res_filt >> 4) * (s->model8580 ? 0.085 : 0.075);
    if (damp < 0.08) damp = 0.08;
    while (cycles > 0) {
        int n = cycles < STEP ? cycles : STEP;
        cycles -= n;
        double filt_in = 0, direct = 0;
        for (int i = 0; i < 3; i++) {
            sid_voice *v = &s->v[i];
            /* oscillator */
            uint32_t prev = v->acc;
            if (!(v->ctrl & 8)) v->acc = (v->acc + v->freq * (uint32_t)n) & 0xffffff;
            if (!(prev & 0x080000) && (v->acc & 0x080000)) { /* noise clock on bit 19 rise */
                uint32_t bit = ((v->noise >> 22) ^ (v->noise >> 17)) & 1;
                v->noise = ((v->noise << 1) | bit) & 0x7fffff;
            }
            env_clock(v, n);
        }
        /* hard sync: when source msb rises, reset dest */
        for (int i = 0; i < 3; i++) {
            sid_voice *src = &s->v[(i + 2) % 3];
            uint8_t msb = (uint8_t)(src->acc >> 23);
            if ((s->v[i].ctrl & 2) && msb && !src->msb_prev) s->v[i].acc = 0;
        }
        for (int i = 0; i < 3; i++) s->v[i].msb_prev = (uint8_t)(s->v[(i + 2) % 3].acc >> 23);
        for (int i = 0; i < 3; i++) {
            if (s->mute_mask & (1 << i)) continue;
            if (i == 2 && (s->mode_vol & 0x80) && !(s->res_filt & 4)) continue; /* voice 3 off */
            double o = (voice_wave(s, i) - 0x800) * (double)s->v[i].env / (255.0 * 2048.0);
            if (s->res_filt & (1 << i)) filt_in += o; else direct += o;
        }
        /* state variable filter */
        double hp = filt_in - s->lp - damp * s->bp;
        s->bp += w * hp;
        s->lp += w * s->bp;
        if (s->bp > 4) s->bp = 4; if (s->bp < -4) s->bp = -4;
        if (s->lp > 4) s->lp = 4; if (s->lp < -4) s->lp = -4;
        double f = 0;
        if (s->mode_vol & 0x10) f += s->lp;
        if (s->mode_vol & 0x20) f += s->bp;
        if (s->mode_vol & 0x40) f += hp;
        double mix = (direct + f) * vol / 15.0;
        /* 6581 volume-register DC offset makes $d418 writes audible (digi playback) */
        if (!s->model8580) mix += vol * 0.012;
        s->acc_out += mix * n; s->acc_n += n;
        s->frac += n;
        if (s->frac >= s->cyc_per_sample) {
            s->frac -= s->cyc_per_sample;
            double smp = s->acc_out / s->acc_n;
            s->acc_out = 0; s->acc_n = 0;
            /* DC blocker */
            double y = smp - s->dc_prev_in + 0.9995 * s->dc;
            s->dc_prev_in = smp; s->dc = y;
            y *= 0.36;
            if (y > 1) y = 1; if (y < -1) y = -1;
            if (s->out_len < s->out_cap) s->out[s->out_len++] = (float)y;
        }
    }
}
