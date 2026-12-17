#include "sndroute.h"
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <string.h>
#include <stdlib.h>

/* OPL patches: mod20,car20,mod40,car40,mod60,car60,mod80,car80,mode0,care0,c0 */
static const uint8_t P_TRI[11]   = {0x21, 0x21, 0x2a, 0x00, 0xf2, 0xf2, 0x05, 0x05, 0x00, 0x00, 0x00};
static const uint8_t P_SAW[11]   = {0x21, 0x21, 0x12, 0x00, 0xf2, 0xf2, 0x05, 0x05, 0x00, 0x00, 0x0c};
static const uint8_t P_PULSE[11] = {0x22, 0x21, 0x1c, 0x00, 0xf2, 0xf2, 0x05, 0x05, 0x00, 0x00, 0x08};
static const uint8_t P_NOISE[11] = {0x2f, 0x21, 0x06, 0x0a, 0xf4, 0xf6, 0x08, 0x08, 0x00, 0x00, 0x0e};
/* Apple effects: bright square for pitch sweeps, short percussive hit for event starts */
static const uint8_t P_A2TONE[11] = {0x02, 0x01, 0x1c, 0x0c, 0xf6, 0xf6, 0x46, 0x46, 0x00, 0x00, 0x08}; /* no sustain: each step is a decaying blip */
static const uint8_t P_A2HIT[11] = {0x0f, 0x01, 0x04, 0x08, 0xf8, 0xf8, 0xf8, 0xf7, 0x00, 0x00, 0x0e};

static const double sid_attack_ms[16] = {2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000};
static const double sid_decay_ms[16] = {6, 24, 48, 72, 114, 168, 204, 240, 300, 750, 1500, 2400, 3000, 9000, 15000, 24000};
static const double opl_attack_ms[16] = {1e9, 2826, 1413, 706, 353, 176, 88, 44, 22, 11, 5.5, 2.8, 1.4, 0.7, 0.35, 0.0};
static const double opl_decay_ms[16] = {1e9, 39280, 19640, 9820, 4910, 2455, 1227, 614, 307, 153, 77, 38, 19, 9.6, 4.8, 2.4};

static int closest(const double *tab, double ms) {
    int best = 1; double bd = 1e18;
    for (int r = 1; r < 16; r++) { double d = fabs(log((tab[r] + 0.2) / (ms + 0.2))); if (d < bd) { bd = d; best = r; } }
    return best;
}

void snd_init(sndroute *s, int is_apple, double cpu_hz, double rate) {
    float *mx = s->mix; int mc = s->mix_cap;
    float *a = s->sid_music.out, *b = s->sid_sfx.out, *c = s->opl.out; int ac = s->sid_music.out_cap, bc = s->sid_sfx.out_cap, cc = s->opl.out_cap;
    midi_out_fn mf = s->midi; void *mu = s->midi_user;
    memset(s, 0, sizeof *s);
    s->midi = mf; s->midi_user = mu;
    s->sid_music.out = a; s->sid_music.out_cap = ac; s->sid_sfx.out = b; s->sid_sfx.out_cap = bc; s->opl.out = c; s->opl.out_cap = cc;
    s->mix = mx; s->mix_cap = mc;
    if (!s->mix) { s->mix_cap = 8192; s->mix = (float *)calloc((size_t)s->mix_cap, sizeof(float)); }
    s->is_apple = is_apple; s->cpu_hz = cpu_hz; s->rate = rate;
    sid_init(&s->sid_music, cpu_hz, rate, 0);
    sid_init(&s->sid_sfx, cpu_hz, rate, 0);
    opl_init(&s->opl, rate, cpu_hz);
    opl_write(&s->opl, 0x01, 0x20);
    s->music_lo = 0; s->music_hi = 0; s->sfx_lo = 0; s->sfx_hi = 0;
    memset(s->opl_wave, 0xff, sizeof s->opl_wave);
    s->master = 1.0f;
    s->a2_midi_note = -1; s->a2_midi_prog = -1;
    for (int i = 0; i < 3; i++) { s->mv[i].note = -1; s->mv[i].chan = i; s->mv[i].prog = -1; }
}

void snd_set_classifier(sndroute *s, uint16_t mlo, uint16_t mhi, uint16_t slo, uint16_t shi) {
    s->music_lo = mlo; s->music_hi = mhi; s->sfx_lo = slo; s->sfx_hi = shi;
}

void snd_all_notes_off(sndroute *s) {
    for (int ch = 0; ch < 9; ch++) opl_write(&s->opl, 0xb0 + ch, s->opl.reg[0xb0 + ch] & ~0x20);
    if (s->midi) for (int c = 0; c < 16; c++) { s->midi(s->midi_user, (uint8_t)(0xb0 | c), 123, 0); }
    for (int i = 0; i < 3; i++) s->mv[i].note = -1;
    s->a2_note_on = 0;
}

void snd_set_devices(sndroute *s, int music_dev, int sfx_dev) {
    snd_all_notes_off(s);
    s->music_dev = music_dev; s->sfx_dev = sfx_dev;
    if ((music_dev == DEV_MIDI || sfx_dev == DEV_MIDI) && s->midi) {
        for (int c = 0; c < 16; c++) {
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 121, 0);     /* reset controllers */
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 7, 127);     /* channel volume */
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 11, 127);    /* expression */
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 101, 0);     /* pitch-bend range = 2 semitones */
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 100, 0);
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 6, 2);
            s->midi(s->midi_user, (uint8_t)(0xb0 | c), 38, 0);
        }
        for (int i = 0; i < 3; i++) s->mv[i].prog = -1;
    }
}

static double sid_hz(const uint8_t *r, int v) { return (r[v * 7] | (r[v * 7 + 1] << 8)) * 985248.0 / 16777216.0; }

/* ---- FM translation of one SID voice ---- */
static void fm_voice(sndroute *s, int view, int v) {
    const uint8_t *r = s->view[view].reg;
    int ch = view * 3 + v;
    uint8_t ctrl = r[v * 7 + 4];
    int wave = ctrl >> 4;
    int gate = (ctrl & 1) && wave && !(ctrl & 8);
    const uint8_t *p = (wave & 8) ? P_NOISE : (wave & 4) ? P_PULSE : (wave & 2) ? P_SAW : P_TRI;
    int widx = (wave & 8) ? 3 : (wave & 4) ? 2 : (wave & 2) ? 1 : 0;
    uint8_t ad = r[v * 7 + 5], sr = r[v * 7 + 6];
    int ar = closest(opl_attack_ms, sid_attack_ms[ad >> 4]);
    int dr = closest(opl_decay_ms, sid_decay_ms[ad & 15]);
    int rr = closest(opl_decay_ms, sid_decay_ms[sr & 15]);
    int sus = sr >> 4;
    int sl = sus == 0 ? 15 : (int)(-20.0 * log10(sus / 15.0) / 3.0 + 0.5);
    if (sl > 15) sl = 15;
    int vol = r[0x18] & 15;
    double att_db = vol ? -20.0 * log10(vol / 15.0) : 96;
    int tl = (int)(att_db / 0.75);
    uint8_t pat[11];
    memcpy(pat, p, 11);
    pat[5] = (uint8_t)((ar << 4) | dr); pat[4] = pat[5];
    pat[7] = (uint8_t)((sl << 4) | rr); pat[6] = pat[7];
    int car_tl = (pat[3] & 63) + tl + (view == 1 ? 2 : 4); /* music sits a little under the effects */
    if (car_tl > 63) car_tl = 63;
    pat[3] = (uint8_t)car_tl;
    /* filter cutoff darkens the tone when the voice is routed through the filter */
    if (r[0x17] & (1 << v)) {
        int fc = (r[0x16] << 3) | (r[0x15] & 7);
        int extra = (2047 - fc) / 180;
        int mtl = (pat[2] & 63) + extra; if (mtl > 63) mtl = 63;
        pat[2] = (uint8_t)mtl;
    }
    if (s->opl_wave[view][v] != (uint8_t)(widx | (ar << 2)) || 1) {
        opl_set_patch(&s->opl, ch, pat);
        s->opl_wave[view][v] = (uint8_t)(widx | (ar << 2));
    }
    double hz = sid_hz(r, v);
    if (widx == 3) { hz = 80.0 + hz * 0.06; if (hz > 1200) hz = 1200; } /* noise: pitch only colours it; keep it low and dull */
    if (gate && !s->opl_gate[view][v]) { opl_note(&s->opl, ch, hz, 0); opl_note(&s->opl, ch, hz, 1); }
    else opl_note(&s->opl, ch, hz, gate);
    s->opl_gate[view][v] = (int8_t)gate;
}

/* ---- MIDI translation of one SID voice ---- */
static void midi_voice_update(sndroute *s, int view, int v) {
    if (!s->midi) return;
    const uint8_t *r = s->view[view].reg;
    midi_voice *mv = &s->mv[v];
    uint8_t ctrl = r[v * 7 + 4];
    int wave = ctrl >> 4;
    int gate = (ctrl & 1) && wave && !(ctrl & 8);
    double hz = sid_hz(r, v);
    int chan = v;
    if (wave & 8) { /* noise -> GM percussion */
        if (gate && mv->note < 0) {
            int drum = hz > 2500 ? 42 : hz > 600 ? 38 : 36;
            int vel = 60 + (r[v * 7 + 6] >> 4) * 4;
            s->midi(s->midi_user, 0x99, (uint8_t)drum, (uint8_t)vel);
            s->midi(s->midi_user, 0x89, (uint8_t)drum, 0);
            mv->note = 1000;
        } else if (!gate) mv->note = -1;
        return;
    }
    int prog = (wave & 4) ? 80 : (wave & 2) ? 81 : 73;
    if (gate && prog != mv->prog) { s->midi(s->midi_user, (uint8_t)(0xc0 | chan), (uint8_t)prog, 0); mv->prog = prog; }
    if (!gate || hz < 20) {
        if (mv->note >= 0 && mv->note < 128) s->midi(s->midi_user, (uint8_t)(0x80 | chan), (uint8_t)mv->note, 0);
        mv->note = -1;
        return;
    }
    double n = 69 + 12 * log2(hz / 440.0);
    if (mv->note >= 0 && mv->note < 128) {
        double off = n - mv->note;
        if (fabs(off) <= 1.9) { /* glide / vibrato -> pitch bend (range +-2) */
            int bend = 8192 + (int)(off / 2.0 * 8191);
            if (bend < 0) bend = 0; if (bend > 16383) bend = 16383;
            s->midi(s->midi_user, (uint8_t)(0xe0 | chan), (uint8_t)(bend & 127), (uint8_t)(bend >> 7));
            return;
        }
        s->midi(s->midi_user, (uint8_t)(0x80 | chan), (uint8_t)mv->note, 0);
    }
    int note = (int)lround(n);
    if (note < 0) note = 0; if (note > 127) note = 127;
    int vol = r[0x18] & 15;
    int vel = 88 + vol * 2 + (r[v * 7 + 6] >> 4);
    if (vel > 127) vel = 127;
    s->midi(s->midi_user, (uint8_t)(0xe0 | chan), 0, 64);
    s->midi(s->midi_user, (uint8_t)(0x90 | chan), (uint8_t)note, (uint8_t)vel);
    mv->note = note;
}

static int classify(sndroute *s, uint16_t pc) {
    if (s->music_hi && pc >= s->music_lo && pc < s->music_hi) return 0;
    if (s->sfx_hi && pc >= s->sfx_lo && pc < s->sfx_hi) return 1;
    return -1;
}

void snd_sid_write(sndroute *s, int reg, uint8_t v, uint16_t pc) {
    reg &= 31;
    int cls = classify(s, pc);
    if (cls < 0) {
        /* unknown writer: voice 3 counts as effects, voices 1-2 as music, globals to both */
        if (reg < 21) cls = reg / 7 == 2 ? 1 : 0;
    }
    for (int view = 0; view < 2; view++) {
        if (reg < 21 && cls != view) continue;
        s->view[view].reg[reg] = v;
        if (reg < 21) s->view[view].touched |= (uint8_t)(1 << (reg / 7));
        sid_chip *sc = view ? &s->sid_sfx : &s->sid_music;
        sid_write(sc, reg, v);
        int dev = view ? s->sfx_dev : s->music_dev;
        if (dev == DEV_FM) {
            if (reg < 21) fm_voice(s, view, reg / 7);
            else for (int i = 0; i < 3; i++) if (s->view[view].touched & (1 << i)) fm_voice(s, view, i);
        } else if (dev == DEV_MIDI) {
            if (reg < 21) { int vv = reg / 7; if ((reg % 7) <= 1 || (reg % 7) == 4) midi_voice_update(s, view, vv); }
            else if (reg == 0x18 && s->midi) for (int c = 0; c < 3; c++) s->midi(s->midi_user, (uint8_t)(0xb0 | c), 7, (uint8_t)(70 + (v & 15) * 3 + 12));
        }
    }
}

void snd_clock(sndroute *s, int cycles) {
    if (s->is_apple) return;
    if (s->music_dev == DEV_ORIGINAL && s->sfx_dev != DEV_ORIGINAL) sid_clock(&s->sid_music, cycles);
    if ((s->sfx_dev == DEV_ORIGINAL || s->sfx_dev == DEV_DIGI) && s->music_dev != DEV_ORIGINAL) sid_clock(&s->sid_sfx, cycles);
    if (s->music_dev == DEV_FM || s->sfx_dev == DEV_FM) opl_clock(&s->opl, cycles);
}

/* ---- Apple II speaker translation ---- */
void snd_speaker(sndroute *s, uint64_t cycle) {
    if (s->n_spk < 2048) s->spk_t[s->n_spk++] = (uint32_t)(cycle - s->spk_last);
    s->spk_last = cycle;
}

void snd_apple_frame(sndroute *s, uint64_t frame_start, int frame_cycles) {
    (void)frame_start; (void)frame_cycles;
    s->n_spk = 0;
    /* percussive hits are keyed off one frame after they start */
    if (s->a2_hit_frames > 0 && --s->a2_hit_frames == 0) opl_write(&s->opl, 0xb1, s->opl.reg[0xb1] & ~0x20);
}

/* Apple sound engine events (hooked at the game's own routines):
   event = start of a sound (pattern x, sweep y); step = one value of the pitch sweep (0 = end) */
void snd_apple_event(sndroute *s, int x, int y) {
    (void)y;
    if (s->sfx_dev == DEV_FM) {
        opl_set_patch(&s->opl, 1, P_A2HIT);
        double hz = x == 1 ? 180 : x == 13 ? 90 : x == 15 ? 60 : 130 + x * 10;
        opl_note(&s->opl, 1, hz, 0); opl_note(&s->opl, 1, hz, 1);
        s->a2_hit_frames = 2;
    }
    if (s->sfx_dev == DEV_MIDI && s->midi) {
        int drum = x == 1 ? 38 : x == 13 ? 49 : x == 15 ? 36 : 42;
        s->midi(s->midi_user, 0x99, (uint8_t)drum, 118);
        s->midi(s->midi_user, 0x89, (uint8_t)drum, 0);
    }
}

void snd_apple_step(sndroute *s, int v) {
    double hz = v ? 2400.0 / (v + 2) : 0;   /* small step = short click spacing = high pitch */
    if (s->sfx_dev == DEV_FM) {
        if (!v) { if (s->a2_note_on) opl_note(&s->opl, 0, s->a2_hz, 0); s->a2_note_on = 0; return; }
        if (!s->a2_note_on) opl_set_patch(&s->opl, 0, P_A2TONE);
        opl_note(&s->opl, 0, hz, 0); opl_note(&s->opl, 0, hz, 1); /* retrigger: blip per step */
        s->a2_note_on = 1; s->a2_hz = hz;
    }
    if (s->sfx_dev == DEV_MIDI && s->midi) {
        int note = v ? (int)lround(69 + 12 * log2(hz / 440.0)) : -1;
        if (note > 108) note = 108;
        if (s->a2_midi_note >= 0) s->midi(s->midi_user, 0x80, (uint8_t)s->a2_midi_note, 0);
        if (note >= 0) {
            if (s->a2_midi_prog != 13) { s->midi(s->midi_user, 0xc0, 13, 0); s->a2_midi_prog = 13; } /* xylophone: decays like the speaker blips */
            s->midi(s->midi_user, 0x90, (uint8_t)note, (uint8_t)(v >= 10 ? 84 : 112));
        }
        s->a2_midi_note = note;
    }
}

void snd_mix(sndroute *s, const float *orig, int n) {
    if (n > s->mix_cap) n = s->mix_cap;
    s->mix_len = n;
    for (int i = 0; i < n; i++) s->mix[i] = 0;
    if (s->is_apple) {
        if (s->sfx_dev == DEV_ORIGINAL) for (int i = 0; i < n; i++) s->mix[i] += orig[i];
        if (s->sfx_dev == DEV_FM) {
            static float tmp[8192];
            opl_render(&s->opl, tmp, n);
            for (int i = 0; i < n; i++) s->mix[i] += tmp[i] * 0.9f;
        }
    } else {
        int split = s->music_dev != s->sfx_dev || (s->music_dev != DEV_ORIGINAL);
        if (!split || (s->music_dev == DEV_ORIGINAL && s->sfx_dev == DEV_ORIGINAL)) {
            for (int i = 0; i < n; i++) s->mix[i] += orig[i];
        } else {
            if (s->music_dev == DEV_ORIGINAL) { int m = s->sid_music.out_len < n ? s->sid_music.out_len : n; for (int i = 0; i < m; i++) s->mix[i] += s->sid_music.out[i]; }
            if (s->sfx_dev == DEV_ORIGINAL) { int m = s->sid_sfx.out_len < n ? s->sid_sfx.out_len : n; for (int i = 0; i < m; i++) s->mix[i] += s->sid_sfx.out[i]; }
            if (s->sfx_dev == DEV_DIGI) { /* Sound Blaster DSP: 8-bit, 11 kHz sample-and-hold, like a period digitised effect */
                int m = s->sid_sfx.out_len < n ? s->sid_sfx.out_len : n;
                for (int i = 0; i < m; i++) {
                    if (s->digi_hold-- <= 0) { s->digi_hold = 3; float q = floorf(s->sid_sfx.out[i] * 1.6f * 127.0f) / 127.0f; s->digi_last = q; }
                    s->mix[i] += s->digi_last;
                }
            }
            if (s->music_dev == DEV_FM || s->sfx_dev == DEV_FM) { int m = s->opl.out_len < n ? s->opl.out_len : n; for (int i = 0; i < m; i++) s->mix[i] += s->opl.out[i]; }
        }
        s->sid_music.out_len = 0; s->sid_sfx.out_len = 0; s->opl.out_len = 0;
    }
    for (int i = 0; i < n; i++) { float v = s->mix[i] * s->master; s->mix[i] = v > 1 ? 1 : v < -1 ? -1 : v; }
}
