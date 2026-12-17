#include "apple2.h"
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include "font.h"

#define CYCLES_PER_LINE 65
#define LINES 262
#define CYCLES_PER_FRAME (CYCLES_PER_LINE * LINES)
#define CPU_HZ 1020484.0

static const uint32_t pal16[16] = {
    0xff000000, 0xffdd0033, 0xff000099, 0xffdd22dd, 0xff007722, 0xff555555, 0xff2222ff, 0xff66aaff,
    0xff885500, 0xffff6600, 0xffaaaaaa, 0xffff9988, 0xff11dd00, 0xffffff00, 0xff44ff99, 0xffffffff};

static void logf_(apple2 *m, const char *fmt, ...) {
    if (!m->log) return;
    char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    m->log(b);
}

/* ---------------- Disk II ---------------- */
static const uint8_t dos_of_phys[16] = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
static const uint8_t wr62[64] = {
    0x96, 0x97, 0x9a, 0x9b, 0x9d, 0x9e, 0x9f, 0xa6, 0xa7, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb2, 0xb3,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xcb, 0xcd, 0xce, 0xcf, 0xd3,
    0xd6, 0xd7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe5, 0xe6, 0xe7, 0xe9, 0xea, 0xeb, 0xec,
    0xed, 0xee, 0xef, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};

static void encode62(const uint8_t *src, uint8_t *nib343) {
    uint8_t buf[342];
    static const uint8_t flip[4] = {0, 2, 1, 3};
    for (int i = 0; i < 86; i++) {
        uint8_t v = 0;
        v |= flip[src[i] & 3];
        v |= (uint8_t)(flip[src[i + 86] & 3] << 2);
        if (i + 172 < 256) v |= (uint8_t)(flip[src[i + 172] & 3] << 4);
        buf[i] = v;
    }
    for (int i = 0; i < 256; i++) buf[86 + i] = src[i] >> 2;
    uint8_t prev = 0;
    for (int i = 0; i < 342; i++) { nib343[i] = wr62[(buf[i] ^ prev) & 0x3f]; prev = buf[i]; }
    nib343[342] = wr62[prev & 0x3f];
}

static int decode62(const uint8_t *nib343, uint8_t *dst) {
    static int8_t rd[256]; static int init;
    if (!init) { memset(rd, -1, sizeof rd); for (int i = 0; i < 64; i++) rd[wr62[i]] = (int8_t)i; init = 1; }
    uint8_t buf[342], prev = 0;
    for (int i = 0; i < 342; i++) { int v = rd[nib343[i]]; if (v < 0) return -1; prev ^= (uint8_t)v; buf[i] = prev; }
    if (rd[nib343[342]] != prev) return -2;
    static const uint8_t flip[4] = {0, 2, 1, 3};
    for (int i = 0; i < 256; i++) {
        uint8_t lo;
        if (i < 86) lo = flip[buf[i] & 3];
        else if (i < 172) lo = flip[(buf[i - 86] >> 2) & 3];
        else lo = flip[(buf[i - 172] >> 4) & 3];
        dst[i] = (uint8_t)((buf[86 + i] << 2) | lo);
    }
    return 0;
}

static void nibblize_track(a2_disk *d, int t) {
    uint8_t *n = d->nib[t];
    int p = 0;
    memset(n, 0xff, A2_TRACK_NIBS);
    p += 48;
    for (int ps = 0; ps < 16; ps++) {
        uint8_t vol = 254, sec = (uint8_t)ps, trk = (uint8_t)t, ck = (uint8_t)(vol ^ trk ^ sec);
        n[p++] = 0xd5; n[p++] = 0xaa; n[p++] = 0x96;
        n[p++] = (uint8_t)((vol >> 1) | 0xaa); n[p++] = (uint8_t)(vol | 0xaa);
        n[p++] = (uint8_t)((trk >> 1) | 0xaa); n[p++] = (uint8_t)(trk | 0xaa);
        n[p++] = (uint8_t)((sec >> 1) | 0xaa); n[p++] = (uint8_t)(sec | 0xaa);
        n[p++] = (uint8_t)((ck >> 1) | 0xaa); n[p++] = (uint8_t)(ck | 0xaa);
        n[p++] = 0xde; n[p++] = 0xaa; n[p++] = 0xeb;
        p += 6;
        n[p++] = 0xd5; n[p++] = 0xaa; n[p++] = 0xad;
        encode62(&d->dsk[(t * 16 + dos_of_phys[ps]) * 256], &n[p]);
        p += 343;
        n[p++] = 0xde; n[p++] = 0xaa; n[p++] = 0xeb;
        p += 20;
    }
}

static void denibblize_track(apple2 *m, int t) {
    a2_disk *d = &m->disk;
    uint8_t *n = d->nib[t];
    int L = A2_TRACK_NIBS;
    for (int i = 0; i < L; i++) {
        if (n[i] == 0xd5 && n[(i + 1) % L] == 0xaa && n[(i + 2) % L] == 0x96) {
            uint8_t sec = (uint8_t)(((n[(i + 7) % L] << 1) | 1) & n[(i + 8) % L]);
            for (int j = i + 11; j < i + 11 + 60; j++) {
                if (n[j % L] == 0xd5 && n[(j + 1) % L] == 0xaa && n[(j + 2) % L] == 0xad) {
                    uint8_t raw[343], out[256];
                    for (int k = 0; k < 343; k++) raw[k] = n[(j + 3 + k) % L];
                    if (sec < 16 && decode62(raw, out) == 0) memcpy(&d->dsk[(t * 16 + dos_of_phys[sec]) * 256], out, 256);
                    break;
                }
            }
        }
    }
    d->track_dirty[t] = 0;
}

void a2_flush_disk(apple2 *m) {
    for (int t = 0; t < 35; t++) if (m->disk.track_dirty[t]) denibblize_track(m, t);
}


/* ---------------- WOZ bit-level disk ---------------- */
#define WOZ_BIT_CYCLES 4.082   /* 4 us bit cell at 1.0205 MHz */

static int woz_bit(const a2_woz *w, int qt, uint64_t abs_bit, uint32_t *rng) {
    if (qt < 0 || qt >= 160 || !w->bits[qt] || !w->nbits[qt]) { *rng = *rng * 1103515245u + 12345u; return (*rng >> 16) & 1; }
    uint32_t i = (uint32_t)(abs_bit % w->nbits[qt]);
    return (w->bits[qt][i >> 3] >> (7 - (i & 7))) & 1;
}

static uint8_t woz_read(apple2 *m) {
    a2_disk *d = &m->disk;
    uint64_t now = m->cpu.cycles;
    uint64_t target = (uint64_t)(now / WOZ_BIT_CYCLES);
    int qt = d->phase * 2;
    if (target > d->last_bit_abs + 64) d->last_bit_abs = target - 64;
    while (d->last_bit_abs < target) {
        uint64_t b = d->last_bit_abs++;
        int bit = woz_bit(m->woz, qt, b, &d->rng);
        if (d->sreg & 0x80) {
            if (bit) { d->full_val = d->sreg; d->full_until = (uint64_t)((b + 2) * WOZ_BIT_CYCLES); /* nibble stays readable ~2 bit cells */ d->sreg = 1; }
        } else d->sreg = (uint8_t)((d->sreg << 1) | bit);
    }
    if (now < d->full_until) return d->full_val;
    return d->sreg;
}

/* decode a quarter track to a nibble stream (two revolutions), used by the boot-PROM HLE */
static int woz_nibbles(const a2_woz *w, int qt, uint8_t *out, int max) {
    if (qt < 0 || qt >= 160 || !w->bits[qt]) return 0;
    uint32_t n = w->nbits[qt], rng = 1;
    uint8_t sr = 0; int k = 0;
    for (uint64_t b = 0; b < (uint64_t)n * 2 && k < max; b++) {
        sr = (uint8_t)((sr << 1) | woz_bit(w, qt, b, &rng));
        if (sr & 0x80) { out[k++] = sr; sr = 0; }
    }
    return k;
}

int a2_insert_woz(apple2 *m, const uint8_t *z, size_t len) {
    if (len < 12 || (memcmp(z, "WOZ1", 4) && memcmp(z, "WOZ2", 4))) return -1;
    int v2 = z[3] == '2';
    a2_woz *w = (a2_woz *)calloc(1, sizeof *w);
    w->blob = (uint8_t *)malloc(len);
    memcpy(w->blob, z, len);
    const uint8_t *tmap = NULL; size_t trks = 0, trks_len = 0;
    int wp = 1;
    size_t p = 12;
    while (p + 8 <= len) {
        uint32_t ln = (uint32_t)(z[p + 4] | (z[p + 5] << 8) | (z[p + 6] << 16) | ((uint32_t)z[p + 7] << 24));
        if (!memcmp(z + p, "TMAP", 4)) tmap = w->blob + p + 8;
        if (!memcmp(z + p, "TRKS", 4)) { trks = p + 8; trks_len = ln; }
        if (!memcmp(z + p, "INFO", 4)) wp = z[p + 10];
        p += 8 + (size_t)ln;
    }
    if (!tmap || !trks) { free(w->blob); free(w); return -1; }
    for (int q = 0; q < 160; q++) {
        int t = tmap[q];
        if (t == 0xff) continue;
        if (!v2) {
            size_t o = trks + (size_t)t * 6656;
            if (o + 6656 > trks + trks_len) continue;
            w->bits[q] = w->blob + o;
            w->nbits[q] = (uint32_t)(w->blob[o + 6648] | (w->blob[o + 6649] << 8));
        } else {
            size_t e = trks + (size_t)t * 8;
            uint32_t sb = (uint32_t)(z[e] | (z[e + 1] << 8));
            uint32_t bits = (uint32_t)(z[e + 4] | (z[e + 5] << 8) | (z[e + 6] << 16) | ((uint32_t)z[e + 7] << 24));
            if ((size_t)sb * 512 + (bits + 7) / 8 > len) continue;
            w->bits[q] = w->blob + (size_t)sb * 512;
            w->nbits[q] = bits;
        }
    }
    if (m->woz) { free(m->woz->blob); free(m->woz); }
    m->woz = w;
    m->disk.is_woz = 1;
    m->disk.write_protect = (uint8_t)(wp ? 1 : 0);
    m->disk.rng = 0x1234567;
    memset(m->disk.dsk, 0, sizeof m->disk.dsk);
    return 0;
}

static uint8_t disk_io(apple2 *m, int r, int write, uint8_t val) {
    a2_disk *d = &m->disk;
    if (r < 8) {
        int ph = r >> 1, on = r & 1;
        if (m->trace > 1) logf_(m, "phase %d %s pc=%04x pos=%d", ph, on ? "on" : "off", m->cpu.pc, d->phase);
        if (on) d->phases |= (uint8_t)(1 << ph); else d->phases &= (uint8_t)~(1 << ph);
        if (on) {
            int diff = (ph - (d->phase & 3)) & 3; /* phase = half-track position; magnet n pulls position n mod 4 */
            if (diff == 1) d->phase += 1;
            else if (diff == 3) d->phase -= 1;
            if (d->phase < 0) d->phase = 0;
            if (d->phase > 69) d->phase = 69;
        }
        return 0xff;
    }
    switch (r) {
    case 8: if (d->motor) d->motor_off_at = m->cpu.cycles + 1000000; break; /* controller keeps spinning ~1 s */
    case 9: d->motor = 1; d->motor_off_at = 0; break;
    case 10: d->drive = 0; break;
    case 11: d->drive = 1; break;
    case 12: d->q6 = 0; break;
    case 13: d->q6 = 1; break;
    case 14: d->q7 = 0; break;
    case 15: d->q7 = 1; break;
    }
    if (write && (r == 13 || r == 15)) d->latch = val;
    if (d->motor_off_at && m->cpu.cycles >= d->motor_off_at) { d->motor = 0; d->motor_off_at = 0; }
    int trk = d->phase / 2;
    if (d->drive != 0 || trk > 34) return 0xff;
    if (d->is_woz) {
        if (r == 12 && d->motor && !d->q7) { d->reads_frame++; return woz_read(m); }
        if (r == 14 && !d->q7) return d->write_protect ? 0x80 : 0x00;
        if (r == 12 || r == 14) return d->q6 ? (d->write_protect ? 0x80 : 0) : 0;
        return 0xff; /* writes to a WOZ are ignored (read-only original) */
    }
    if (r == 12 && d->motor) {
        d->reads_frame++;
        /* the disk spins at 32 CPU cycles per nibble; a nibble is delivered once (bit 7 set),
           re-reads of the same nibble window see the latch with bit 7 clear */
        int idx = (int)((m->cpu.cycles / 32) % A2_TRACK_NIBS);
        if (d->q7) { /* write */
            d->nib[trk][idx] = d->latch;
            d->track_dirty[trk] = 1; d->dirty = 1;
            d->pos = idx;
            return 0;
        }
        if (idx == d->pos && d->last_read_cycle) return d->nib[trk][idx] & 0x7f;
        d->pos = idx; d->last_read_cycle = 1;
        return d->nib[trk][idx];
    }
    if (r == 14 && !d->q7) return d->write_protect ? 0x80 : 0x00; /* sense write protect when Q6 high */
    if (r == 14) return d->q6 ? (d->write_protect ? 0x80 : 0) : 0;
    return 0xff;
}

void a2_insert_disk(apple2 *m, const uint8_t *dsk) {
    memcpy(m->disk.dsk, dsk, 143360);
    for (int t = 0; t < 35; t++) nibblize_track(&m->disk, t);
    memset(m->disk.track_dirty, 0, sizeof m->disk.track_dirty);
    m->disk.dirty = 0;
}

/* ---------------- memory ---------------- */
static inline uint8_t *bank_read(apple2 *m, uint16_t a) {
    if (a < 0x200) return m->altzp ? m->aux : m->main;
    if (m->store80 && ((a >= 0x400 && a < 0x800) || (m->hires && a >= 0x2000 && a < 0x4000))) return m->page2 ? m->aux : m->main;
    return m->ramrd ? m->aux : m->main;
}
static inline uint8_t *bank_write(apple2 *m, uint16_t a) {
    if (a < 0x200) return m->altzp ? m->aux : m->main;
    if (m->store80 && ((a >= 0x400 && a < 0x800) || (m->hires && a >= 0x2000 && a < 0x4000))) return m->page2 ? m->aux : m->main;
    return m->ramwrt ? m->aux : m->main;
}

static uint8_t rom_byte(uint16_t a) {
    switch (a) {
    case 0xfffa: return 0xfb; case 0xfffb: return 0x03; /* NMI -> $03FB */
    case 0xfffc: return 0x62; case 0xfffd: return 0xfa;
    case 0xfffe: return 0x40; case 0xffff: return 0xfa;
    case 0xfbb3: return 0x06; /* IIe identification bytes */
    case 0xfbc0: return 0xe0; /* enhanced IIe */
    case 0xfbbf: return 0x00;
    }
    return 0x60;
}

static uint8_t floating_bus(apple2 *m) {
    int c = (int)((m->cpu.cycles - m->frame_start_cycle) % CYCLES_PER_FRAME);
    int line = c / CYCLES_PER_LINE, h = c % CYCLES_PER_LINE - 25;
    if (h < 0 || line >= 192) return 0;
    uint16_t base;
    if (m->hires && !m->text) base = (uint16_t)((m->page2 && !m->store80 ? 0x4000 : 0x2000) + (line & 7) * 0x400 + ((line >> 3) & 7) * 0x80 + (line >> 6) * 0x28);
    else base = (uint16_t)((m->page2 && !m->store80 ? 0x800 : 0x400) + ((line >> 3) & 7) * 0x80 + (line >> 6) * 0x28);
    return m->main[(uint16_t)(base + h)];
}

static void speaker_toggle(apple2 *m) {
    m->speaker ^= 1;
    if (m->n_spk < 4096) m->spk_toggles[m->n_spk++] = (uint32_t)(m->cpu.cycles - m->frame_start_cycle);
    if (m->speaker_hook) m->speaker_hook(m->speaker_hook_user, m->cpu.cycles);
}

static void lc_access(apple2 *m, uint16_t a, int write) {
    int r = a & 0xf;
    m->lc_bank2 = !(r & 8);
    int mode = r & 3;
    m->lc_read = (mode == 0 || mode == 3);
    if (mode == 1 || mode == 3) {
        if (!write) { if (m->lc_prewrite) m->lc_write = 1; m->lc_prewrite = 1; }
        else m->lc_prewrite = 0;
    } else { m->lc_write = 0; m->lc_prewrite = 0; }
}

static uint8_t io_access(apple2 *m, uint16_t a, int write, uint8_t v) {
    uint8_t lo = a & 0xff;
    if (lo < 0x10) {
        if (!write) return m->key;
        switch (lo) {
        case 0x0: m->store80 = 0; break; case 0x1: m->store80 = 1; break;
        case 0x2: m->ramrd = 0; break; case 0x3: m->ramrd = 1; break;
        case 0x4: m->ramwrt = 0; break; case 0x5: m->ramwrt = 1; break;
        case 0x6: m->intcxrom = 0; break; case 0x7: m->intcxrom = 1; break;
        case 0x8: m->altzp = 0; break; case 0x9: m->altzp = 1; break;
        case 0xa: m->slotc3rom = 0; break; case 0xb: m->slotc3rom = 1; break;
        case 0xc: m->col80 = 0; break; case 0xd: m->col80 = 1; break;
        case 0xe: m->altchar = 0; break; case 0xf: m->altchar = 1; break;
        }
        return 0;
    }
    if (lo == 0x10) { m->key &= 0x7f; return (uint8_t)((m->key_down ? 0x80 : 0) | (m->key & 0x7f)); }
    if (lo < 0x20) {
        if (write) return 0;
        int b = 0;
        int vbl = ((m->cpu.cycles - m->frame_start_cycle) % CYCLES_PER_FRAME) >= 192 * CYCLES_PER_LINE;
        switch (lo) {
        case 0x11: b = m->lc_bank2; break; case 0x12: b = m->lc_read; break;
        case 0x13: b = m->ramrd; break; case 0x14: b = m->ramwrt; break;
        case 0x15: b = m->intcxrom; break; case 0x16: b = m->altzp; break;
        case 0x17: b = m->slotc3rom; break; case 0x18: b = m->store80; break;
        case 0x19: b = !vbl; break; case 0x1a: b = m->text; break;
        case 0x1b: b = m->mixed; break; case 0x1c: b = m->page2; break;
        case 0x1d: b = m->hires; break; case 0x1e: b = m->altchar; break;
        case 0x1f: b = m->col80; break;
        }
        return (uint8_t)((b ? 0x80 : 0) | (m->key & 0x7f));
    }
    if (lo >= 0x30 && lo < 0x40) { speaker_toggle(m); return floating_bus(m); }
    if (lo >= 0x50 && lo < 0x60) {
        switch (lo) {
        case 0x50: m->text = 0; break; case 0x51: m->text = 1; break;
        case 0x52: m->mixed = 0; break; case 0x53: m->mixed = 1; break;
        case 0x54: m->page2 = 0; break; case 0x55: m->page2 = 1; break;
        case 0x56: m->hires = 0; break; case 0x57: m->hires = 1; break;
        case 0x5e: if (!m->ioudis || 1) m->dhires = 1; break;
        case 0x5f: m->dhires = 0; break;
        }
        return floating_bus(m);
    }
    if (lo >= 0x60 && lo < 0x70) {
        int r = lo & 7;
        if (r >= 1 && r <= 3) return (m->buttons >> (r - 1)) & 1 ? 0x80 : 0x00;
        if (r >= 4) {
            uint64_t el = m->cpu.cycles - m->paddle_trigger;
            return el < (uint64_t)m->paddle[r - 4] * 11 ? 0x80 : 0x00;
        }
        return 0;
    }
    if (lo == 0x70) { m->paddle_trigger = m->cpu.cycles; return floating_bus(m); }
    if (lo == 0x7e) { if (write) m->ioudis = 1; else return m->ioudis ? 0x80 : 0; return 0; }
    if (lo == 0x7f) { if (write) m->ioudis = 0; else return m->dhires ? 0x80 : 0; return 0; }
    if (lo >= 0x80 && lo < 0x90) { lc_access(m, a, write); return floating_bus(m); }
    if (lo >= 0xe0 && lo < 0xf0) return disk_io(m, lo & 15, write, v);
    return floating_bus(m);
}

static uint8_t mem_read(void *ctx, uint16_t a) {
    apple2 *m = (apple2 *)ctx;
    if (a < 0xc000) return bank_read(m, a)[a];
    if (a < 0xc100) return io_access(m, a, 0, 0);
    if (a < 0xd000) {
        if (a == 0xcfff) m->intcxrom = m->intcxrom; /* expansion ROM release: ignored */
        if (a >= 0xc600 && a < 0xc700 && !m->intcxrom) {
            /* Disk II boot PROM signature bytes (used by slot scans); code itself is HLE */
            static const uint8_t sig[8] = {0xa2, 0x20, 0xa0, 0x00, 0xa2, 0x03, 0x86, 0x3c};
            if (a - 0xc600 < 8) return sig[a - 0xc600];
            if (a == 0xc6ff) return 0x00;
        }
        return 0x60;
    }
    if (m->lc_read) {
        uint8_t *b = m->altzp ? m->aux : m->main;
        if (a < 0xe000 && !m->lc_bank2) return m->lc_bank1[m->altzp][a - 0xd000];
        return b[a];
    }
    return rom_byte(a);
}

static void mem_write(void *ctx, uint16_t a, uint8_t v) {
    apple2 *m = (apple2 *)ctx;
    if (a < 0xc000) { bank_write(m, a)[a] = v; return; }
    if (a < 0xc100) { io_access(m, a, 1, v); return; }
    if (a < 0xd000) return;
    if (m->lc_write) {
        uint8_t *b = m->altzp ? m->aux : m->main;
        if (a < 0xe000 && !m->lc_bank2) m->lc_bank1[m->altzp][a - 0xd000] = v;
        else b[a] = v;
    }
}

static uint16_t hgr_row(int y);
/* ---------------- Monitor / boot PROM HLE ---------------- */
static void push(apple2 *m, uint8_t v) { mem_write(m, (uint16_t)(0x100 | m->cpu.s--), v); }
static uint8_t pull(apple2 *m) { return mem_read(m, (uint16_t)(0x100 | ++m->cpu.s)); }
static void do_rts(apple2 *m) { uint16_t l = pull(m); uint16_t h = pull(m); m->cpu.pc = (uint16_t)(((h << 8) | l) + 1); }

static uint16_t text_row_addr(int row) { return (uint16_t)(0x400 + (row & 7) * 0x80 + (row >> 3) * 0x28); }

static void mon_home(apple2 *m) {
    for (int r = m->main[0x22]; r < m->main[0x23]; r++) for (int c = m->main[0x20]; c < m->main[0x20] + m->main[0x21]; c++) m->main[text_row_addr(r) + c] = 0xa0;
    m->main[0x24] = 0; m->main[0x25] = m->main[0x22];
    uint16_t base = text_row_addr(m->main[0x25]);
    m->main[0x28] = (uint8_t)base; m->main[0x29] = (uint8_t)(base >> 8);
}

static void mon_cout(apple2 *m, uint8_t ch) {
    uint8_t *ch_h = &m->main[0x24], *cv = &m->main[0x25];
    ch |= 0x80;
    if (ch == 0x8d) { *ch_h = 0; (*cv)++; }
    else if (ch == 0x87) {}
    else if (ch == 0x88) { if (*ch_h) (*ch_h)--; }
    else if (ch == 0x8a) (*cv)++;
    else if (ch >= 0xa0) {
        uint8_t inv = m->main[0x32];
        uint8_t out = ch & inv;
        m->main[text_row_addr(*cv) + m->main[0x20] + *ch_h] = out;
        if (++*ch_h >= m->main[0x21]) { *ch_h = 0; (*cv)++; }
    }
    if (*cv >= m->main[0x23]) {
        for (int r = m->main[0x22]; r < m->main[0x23] - 1; r++) memcpy(&m->main[text_row_addr(r)], &m->main[text_row_addr(r + 1)], 40);
        memset(&m->main[text_row_addr(m->main[0x23] - 1)], 0xa0, 40);
        *cv = (uint8_t)(m->main[0x23] - 1);
    }
    uint16_t base = text_row_addr(*cv);
    m->main[0x28] = (uint8_t)base; m->main[0x29] = (uint8_t)(base >> 8);
}

static int disk_read_phys_sector(apple2 *m, int phys, uint8_t *out) {
    int trk = m->disk.phase / 2;
    if (trk > 34) return -1;
    if (m->disk.is_woz) {
        static uint8_t nb[20000];
        int n = woz_nibbles(m->woz, m->disk.phase * 2, nb, (int)sizeof nb);
        for (int i = 0; i + 360 < n; i++) {
            if (nb[i] == 0xd5 && nb[i + 1] == 0xaa && nb[i + 2] == 0x96) {
                uint8_t sec = (uint8_t)(((nb[i + 7] << 1) | 1) & nb[i + 8]);
                if (sec != (phys & 15)) continue;
                for (int j = i + 11; j < i + 60 && j + 346 < n; j++)
                    if (nb[j] == 0xd5 && nb[j + 1] == 0xaa && nb[j + 2] == 0xad) return decode62(&nb[j + 3], out) == 0 ? 0 : -1;
            }
        }
        memset(out, 0, 256);
        return -1;
    }
    if (m->disk.track_dirty[trk]) denibblize_track(m, trk);
    memcpy(out, &m->disk.dsk[(trk * 16 + dos_of_phys[phys & 15]) * 256], 256);
    return 0;
}

static int rom_hle(apple2 *m) {
    cpu6502 *c = &m->cpu;
    uint16_t pc = c->pc;
    switch (pc) {
    case 0xc65c: case 0xc65e: { /* Disk II boot PROM: read sector $3D to ($26), loop until $0800 sectors */
        for (;;) {
            uint8_t buf[256];
            disk_read_phys_sector(m, m->main[0x3d], buf);
            uint16_t dst = (uint16_t)(m->main[0x26] | (m->main[0x27] << 8));
            if (m->trace) logf_(m, "bootrom read phys %d trk %.1f -> %04x ($41=%d $fd=%d)", m->main[0x3d], m->disk.phase / 2.0, dst, m->main[0x41], m->main[0xfd]);
            for (int i = 0; i < 256; i++) mem_write(m, (uint16_t)(dst + i), buf[i]);
            c->cycles += 6000;
            m->main[0x27]++;
            m->main[0x3d]++;
            c->x = m->main[0x2b];
            if (m->main[0x3d] < m->main[0x800]) continue;
            break;
        }
        c->p |= FC; /* PROM exits with carry set (CMP $0800 / BCC not taken) */
        c->pc = 0x0801;
        return 1;
    }
    case 0xc600: a2_boot(m); return 1;
    case 0xc6ef: case 0xc6f0: case 0xc6f2: /* tail of boot PROM loop: more sectors to read, or enter $0801 */
        c->x = m->main[0x2b];
        if (m->main[0x3d] < m->main[0x800]) { c->pc = 0xc65c; return 1; }
        c->p |= FC; c->pc = 0x0801; return 1;
    case 0xfa40: case 0xc3fa: /* IRQ entry (IIe ROM) */
        m->main[0x45] = c->a;
        c->pc = (uint16_t)(m->main[0x3fe] | (m->main[0x3ff] << 8));
        return 1;
    case 0xfa62: case 0xff59: case 0xff65: case 0xff69:
        logf_(m, "game entered Monitor at $%04x", pc);
        c->jammed = 1;
        return 1;
    case 0xfe84: m->main[0x32] = 0xff; break;            /* SETNORM */
    case 0xfe80: m->main[0x32] = 0x3f; break;            /* SETINV */
    case 0xfb2f: /* INIT */
        m->text = 1; m->mixed = 0; m->page2 = 0; m->hires = 0;
        m->main[0x20] = 0; m->main[0x21] = 40; m->main[0x22] = 0; m->main[0x23] = 24;
        break;
    case 0xfb39: case 0xfb3c: case 0xfb4b: /* SETTXT / SETWND */
        if (pc == 0xfb39) m->text = 1;
        m->main[0x22] = pc == 0xfb4b ? c->a : 0; m->main[0x20] = 0; m->main[0x21] = 40; m->main[0x23] = 24;
        m->main[0x25] = 23; { uint16_t b = text_row_addr(23); m->main[0x28] = (uint8_t)b; m->main[0x29] = (uint8_t)(b >> 8); }
        break;
    case 0xfb40: m->text = 0; m->mixed = 1; m->main[0x22] = 20; break; /* SETGR */
    case 0xfe93: m->main[0x36] = 0xf0; m->main[0x37] = 0xfd; break; /* SETVID */
    case 0xfe89: m->main[0x38] = 0x1b; m->main[0x39] = 0xfd; break; /* SETKBD */
    case 0xfc58: mon_home(m); break;
    case 0xfded: case 0xfdf0: case 0xfdf6: mon_cout(m, c->a); break;
    case 0xfdda: { static const char hx[] = "0123456789ABCDEF"; mon_cout(m, (uint8_t)hx[c->a >> 4]); mon_cout(m, (uint8_t)hx[c->a & 15]); } break;
    case 0xfd8e: mon_cout(m, 0x8d); break;
    case 0xfc22: case 0xfc24: { uint16_t b = text_row_addr(m->main[0x25]); m->main[0x28] = (uint8_t)b; m->main[0x29] = (uint8_t)(b >> 8); } break;
    case 0xfb5b: m->main[0x25] = c->a; { uint16_t b = text_row_addr(c->a); m->main[0x28] = (uint8_t)b; m->main[0x29] = (uint8_t)(b >> 8); } break;
    case 0xfc9c: { uint16_t b = text_row_addr(m->main[0x25]); for (int i = m->main[0x24]; i < 40; i++) m->main[b + i] = 0xa0; } break;
    case 0xfc42: { for (int r = m->main[0x25]; r < 24; r++) for (int i = (r == m->main[0x25] ? m->main[0x24] : 0); i < 40; i++) m->main[text_row_addr(r) + i] = 0xa0; } break;
    case 0xfca8: { unsigned a = c->a; c->cycles += (26 + 27 * a + 5 * a * a) / 2; c->a = 0; c->p |= FZ | FC; } break; /* WAIT */
    case 0xff3a: case 0xfbdd: case 0xfbe2: { /* BELL: 1 kHz for 0.1 s */
        for (int i = 0; i < 192; i++) { c->cycles += 500; speaker_toggle(m); }
    } break;
    case 0xfd0c: case 0xfd1b: case 0xfd35: /* RDKEY/KEYIN: blocking -> poll without blocking the frame loop */
        if (m->key & 0x80) { c->a = m->key; m->key &= 0x7f; }
        else { c->cycles += 64; return 1; } /* stay at this PC until a key arrives */
        break;
    case 0xfb1e: { /* PREAD: paddle X -> Y */
        c->y = m->paddle[c->x & 3]; c->cycles += 3 + (uint64_t)c->y * 11;
    } break;
    case 0xf3e2: case 0xf3d8: /* Applesoft HGR/HGR2 */
        if (pc == 0xf3e2) { m->hires = 1; m->text = 0; m->mixed = 1; m->page2 = 0; m->main[0xe6] = 0x20; }
        if (pc == 0xf3d8) { m->hires = 1; m->text = 0; m->mixed = 0; m->page2 = 1; m->main[0xe6] = 0x40; }
        { uint16_t base = pc == 0xf3d8 ? 0x4000 : 0x2000; memset(&m->main[base], 0, 0x2000); }
        break;
    case 0xf6ec: case 0xf6f0: { static const uint8_t hc[8] = {0x00, 0x2a, 0x55, 0x7f, 0x80, 0xaa, 0xd5, 0xff}; m->main[0xe4] = hc[c->x & 7]; } break; /* HCOLOR (X) */
    case 0xf411: case 0xf457: { /* HPOSN / HPLOT0: A=vert, Y:X = horiz */
        int vert = c->a, horiz = c->x | (c->y << 8);
        m->main[0xe0] = c->x; m->main[0xe1] = c->y; m->main[0xe2] = (uint8_t)vert;
        uint16_t base = (uint16_t)((m->main[0xe6] << 8) + hgr_row(vert));
        m->main[0x26] = (uint8_t)base; m->main[0x27] = (uint8_t)(base >> 8);
        int off = horiz / 7, bit = horiz % 7;
        m->main[0xe5] = (uint8_t)off; m->main[0x30] = (uint8_t)(1 << bit);
        uint8_t col = m->main[0xe4];
        if ((off & 1) && ((col & 0x7f) == 0x2a || (col & 0x7f) == 0x55)) col ^= 0x7f;
        m->main[0x1c] = col;
        if (pc == 0xf457) {
            uint16_t a = (uint16_t)(base + off);
            uint8_t v = mem_read(m, a);
            v = (uint8_t)((((v ^ col) & (0x80 | (1 << bit))) ^ v));
            mem_write(m, a, v);
        }
    } break;
    case 0xf3f2: case 0xf3f4: case 0xf3f6: { /* HCLR / BKGND: fill current page ($E6) with colour pattern */
        uint8_t v = pc == 0xf3f2 ? 0 : (pc == 0xf3f4 ? c->a : m->main[0x1c]);
        uint16_t base = (uint16_t)(m->main[0xe6] << 8);
        for (int i = 0; i < 0x2000; i++) {
            uint8_t b = v;
            if ((i & 1) && ((v & 0x7f) == 0x2a || (v & 0x7f) == 0x55)) b ^= 0x7f;
            mem_write(m, (uint16_t)(base + i), b);
        }
    } break;
    case 0xfe2c: { /* MOVE (A1..A2 -> A4) */
        uint16_t a1 = (uint16_t)(m->main[0x3c] | (m->main[0x3d] << 8)), a2 = (uint16_t)(m->main[0x3e] | (m->main[0x3f] << 8)), a4 = (uint16_t)(m->main[0x42] | (m->main[0x43] << 8));
        for (uint32_t i = a1; i <= a2; i++) mem_write(m, a4++, mem_read(m, (uint16_t)i));
    } break;
    default: {
        int known = 0;
        for (int i = 0; i < m->n_unknown; i++) if (m->unknown_calls[i] == pc) known = 1;
        if (!known && m->n_unknown < 64) { m->unknown_calls[m->n_unknown++] = pc; logf_(m, "unhandled ROM call $%04x (ret %02x%02x)", pc, m->main[0x102 + c->s], m->main[0x101 + c->s]); }
    } break;
    }
    do_rts(m);
    c->cycles += 12;
    return 1;
}

/* ---------------- video ---------------- */
static uint16_t hgr_row(int y) { return (uint16_t)((y & 7) * 0x400 + ((y >> 3) & 7) * 0x80 + (y >> 6) * 0x28); }

static void dots_to_pixels(apple2 *m, const uint8_t *dots, uint32_t *out, int colour) {
    /* dots: 560 entries of 0/1. colour via sliding 4-dot window (NTSC phase) */
    for (int x = 0; x < 560; x++) {
        uint32_t px;
        if (!colour) px = dots[x] ? (m->mono == 1 ? 0xff33ff66 : 0xffffffff) : 0xff000000;
        else {
            int ci = 0;
            for (int k = -1; k <= 2; k++) {
                int xx = x + k;
                if (xx >= 0 && xx < 560 && dots[xx]) ci |= 1 << ((xx + 3) & 3);
            }
            px = pal16[ci];
        }
        out[x] = px;
    }
}

static void render_text_row(apple2 *m, int y, int cols80, uint8_t *dots, uint32_t *flashphase) {
    int row = y >> 3, sl = y & 7;
    uint16_t base = (uint16_t)(text_row_addr(row) + ((m->page2 && !m->store80) ? 0x400 : 0));
    for (int i = 0; i < (cols80 ? 80 : 40); i++) {
        uint8_t ch;
        if (cols80) ch = (i & 1) ? m->main[base + i / 2] : m->aux[base + i / 2];
        else ch = m->main[base + i];
        int inv = 0;
        uint8_t code = ch & 0x3f;
        if (ch < 0x40) inv = 1;
        else if (ch < 0x80) { if (m->altchar) { code = ch & 0x3f; inv = ch < 0x60 ? 1 : 0; } else inv = (int)(*flashphase & 1); }
        int g = code < 0x20 ? code + 0x40 : code; /* $00-$1f -> '@'..'_' , $20-$3f -> ' '..'?' */
        int lower = (ch >= 0xe0 && ch < 0xfb) || (m->altchar && ch >= 0x60 && ch < 0x7b);
        uint8_t bits = lower ? font5x7_lower[(ch & 0x1f) - 1 < 0 ? 0 : (ch & 0x1f) - 1][sl] : font5x7[(g - 0x20) & 63][sl];
        if ((ch & 0x1f) == 0 && lower) bits = font5x7[0][sl];
        if (inv) bits ^= 0xfe;
        int w = cols80 ? 7 : 14;
        for (int b = 0; b < 7; b++) {
            int on = (bits >> (7 - b)) & 1;
            if (cols80) dots[i * 7 + b] = (uint8_t)on;
            else dots[i * 14 + b * 2] = dots[i * 14 + b * 2 + 1] = (uint8_t)on;
        }
        (void)w;
    }
}

static void render_frame(apple2 *m) {
    static uint8_t dots[560];
    uint32_t flash = (uint32_t)(m->frame / 16);
    for (int y = 0; y < 192; y++) {
        int textline = m->text || (m->mixed && y >= 160);
        uint32_t *o = &m->fb[(y * 2) * A2_FB_W];
        int colour = m->mono == 0;
        memset(dots, 0, sizeof dots);
        if (textline) {
            render_text_row(m, y, m->col80, dots, &flash);
            colour = 0;
        } else if (m->hires) {
            uint16_t base = (uint16_t)(((m->page2 && !m->store80) ? 0x4000 : 0x2000) + hgr_row(y));
            if (m->dhires && m->col80) {
                for (int i = 0; i < 40; i++) {
                    uint8_t a = m->aux[base + i], b = m->main[base + i];
                    for (int k = 0; k < 7; k++) { dots[i * 14 + k] = (a >> k) & 1; dots[i * 14 + 7 + k] = (b >> k) & 1; }
                }
            } else {
                int prev = 0;
                for (int i = 0; i < 40; i++) {
                    uint8_t v = m->main[base + i];
                    int shift = (v >> 7) & 1;
                    for (int k = 0; k < 7; k++) {
                        int on = (v >> k) & 1;
                        int x = i * 14 + k * 2 + shift;
                        if (x < 560) dots[x] = (uint8_t)on;
                        if (x + 1 < 560) dots[x + 1] = (uint8_t)on;
                    }
                    if (shift && i * 14 < 560) dots[i * 14] = (uint8_t)prev; /* half-dot delay keeps previous bit */
                    prev = (v >> 6) & 1;
                }
            }
        } else { /* lores */
            uint16_t base = (uint16_t)(((m->page2 && !m->store80) ? 0x800 : 0x400) + text_row_addr(y >> 3) - 0x400);
            for (int i = 0; i < 40; i++) {
                uint8_t v = m->main[base + i];
                uint8_t cidx = (y & 4) ? (v >> 4) : (v & 15);
                for (int k = 0; k < 14; k++) dots[i * 14 + k] = (uint8_t)((cidx >> ((i * 14 + k + 1) & 3)) & 1);
            }
        }
        dots_to_pixels(m, dots, o, colour);
        /* scanline doubling */
        memcpy(o + A2_FB_W, o, A2_FB_W * sizeof(uint32_t));
    }
}

/* ---------------- audio from speaker toggles ---------------- */
static void render_audio(apple2 *m) {
    /* speaker cone: +-1 square from the toggle times, DC-blocked (a speaker cannot hold a level) and low-passed */
    double cps = CPU_HZ / m->audio_rate;
    int ti = 0;
    double t = m->audio_frac;
    double lvl = m->spk_level;
    if (lvl != 1 && lvl != -1) lvl = 1;
    while (t < CYCLES_PER_FRAME) {
        /* average the speaker level over this sample period (box filter) */
        double t1 = t + cps, acc = 0, pos = t;
        while (ti < m->n_spk && m->spk_toggles[ti] < t1) {
            double tt = m->spk_toggles[ti] > pos ? m->spk_toggles[ti] : pos;
            acc += lvl * (tt - pos); pos = tt; lvl = -lvl; ti++;
        }
        acc += lvl * (t1 - pos);
        double x = acc / cps;
        double y = 0.996 * (m->spk_hp + x - m->spk_prev);
        m->spk_prev = x; m->spk_hp = y;
        m->spk_lp += (y - m->spk_lp) * 0.5;
        if (m->audio && m->audio_len < m->audio_cap) m->audio[m->audio_len++] = (float)(m->spk_lp * 0.55);
        t = t1;
    }
    m->audio_frac = t - CYCLES_PER_FRAME;
    while (ti < m->n_spk) { lvl = -lvl; ti++; }
    m->spk_level = lvl;
    m->n_spk = 0;
}

/* ---------------- top level ---------------- */
void a2_init(apple2 *m, double audio_rate) {
    float *ab = m->audio; int ac = m->audio_cap;
    void (*lg)(const char *) = m->log;
    a2_woz *wz = m->woz;
    memset(m, 0, sizeof *m);
    m->log = lg; m->woz = wz;
    m->audio = ab; m->audio_cap = ac;
    if (!m->audio) { m->audio_cap = 4096; m->audio = (float *)calloc((size_t)m->audio_cap, sizeof(float)); }
    m->audio_rate = audio_rate;
    m->spk_level = 1;
    m->cpu.ctx = m; m->cpu.rd = mem_read; m->cpu.wr = mem_write;
    m->text = 1;
    m->lc_bank2 = 1;
    for (int i = 0; i < 4; i++) m->paddle[i] = 128;
    for (int i = 0; i < 65536; i++) m->main[i] = m->aux[i] = (i & 2) ? 0xff : 0x00;
    m->disk.write_protect = 0;
}

void a2_boot(apple2 *m) {
    cpu6502 *c = &m->cpu;
    m->disk.phase = 0; m->disk.motor = 1;
    uint8_t buf[256];
    disk_read_phys_sector(m, 0, buf);
    memcpy(&m->main[0x800], buf, 256);
    m->main[0x2b] = 0x60; m->main[0x26] = 0x00; m->main[0x27] = 0x09; m->main[0x3d] = 1; m->main[0x41] = 0;
    /* monitor defaults */
    m->main[0x20] = 0; m->main[0x21] = 40; m->main[0x22] = 0; m->main[0x23] = 24; m->main[0x32] = 0xff;
    m->main[0x3f2] = 0x00; m->main[0x3f3] = 0xe0; m->main[0x3f4] = 0x45;
    for (int i = 0x400; i < 0x800; i++) m->main[i] = 0xa0;
    c->s = 0xfd; c->p = FU | FI; c->x = 0x60; c->a = 0; c->y = 0;
    c->pc = 0x0801;
}

void a2_key(apple2 *m, uint8_t ascii) { m->key = (uint8_t)(ascii | 0x80); m->key_down = 1; }
void a2_key_release(apple2 *m) { m->key_down = 0; }

void a2_run_frame(apple2 *m) {
    cpu6502 *c = &m->cpu;
    m->frame_start_cycle = c->cycles;
    uint64_t end = c->cycles + CYCLES_PER_FRAME;
    while (c->cycles < end) {
        if (m->n_bp) for (int i = 0; i < m->n_bp; i++) if (c->pc == m->bp_from[i]) { logf_(m, "patch $%04x -> $%04x", m->bp_from[i], m->bp_to[i]); c->pc = m->bp_to[i]; }
        if (m->watch_pc && c->pc == m->watch_pc) m->watch_hit = 1;
        if (m->n_hook) for (int i = 0; i < m->n_hook; i++) if (c->pc == m->hook_pc[i]) m->hook_fn(m->hook_user, i);
        if (m->trace_fn) m->trace_fn(m->hook_user, c->pc);
        uint16_t pc = c->pc;
        if (c->jammed) { c->cycles = end; break; }
        if ((pc >= 0xc100 && pc < 0xd000) || (pc >= 0xd000 && !m->lc_read)) rom_hle(m);
        else { if (m->trace) { static uint8_t seen[256]; if (!seen[pc >> 8]) { seen[pc >> 8] = 1; logf_(m, "page %04x frame %llu trk %d lc %d%d", pc, (unsigned long long)m->frame, m->disk.phase / 2, m->lc_read, m->lc_write); } } if (m->trace > 1 && (pc == 0xbd00 || pc == 0xb7b5)) { uint16_t iob = (uint16_t)(c->y | (c->a << 8)); logf_(m, "RWTS call pc=%04x frame %llu iob %04x trk %d sec %d buf %02x%02x cmd %d", pc, (unsigned long long)m->frame, iob, m->main[(uint16_t)(iob + 4)], m->main[(uint16_t)(iob + 5)], m->main[(uint16_t)(iob + 9)], m->main[(uint16_t)(iob + 8)], m->main[(uint16_t)(iob + 12)]); }
            if (m->trace > 2) { static unsigned hist[65536]; hist[pc]++; if (m->frame == 1500 && c->cycles + 10 >= end) { for (int i = 0; i < 65536; i++) if (hist[i] > 2000) logf_(m, "hot %04x %u", i, hist[i]); } } cpu_step(c); }
    }
    m->disk.reads_last = m->disk.reads_frame; m->disk.reads_frame = 0;
    render_frame(m);
    render_audio(m);
    m->frame++;
}

#include <stddef.h>
size_t a2_state_size(void) { return offsetof(apple2, fb); }
void a2_save_state(const apple2 *m, uint8_t *buf) { memcpy(buf, m, offsetof(apple2, fb)); }
void a2_load_state(apple2 *m, const uint8_t *buf) {
    void (*lg)(const char *) = m->log;
    float *ab = m->audio; int ac = m->audio_cap, al = m->audio_len;
    void (*sh)(void *, uint64_t) = m->speaker_hook; void *su = m->speaker_hook_user;
    a2_woz *wz = m->woz;
    void (*hf)(void *, int) = m->hook_fn; void *hku = m->hook_user; void (*tf)(void *, uint16_t) = m->trace_fn;
    memcpy(m, buf, offsetof(apple2, fb));
    m->log = lg; m->audio = ab; m->audio_cap = ac; m->audio_len = al;
    m->speaker_hook = sh; m->speaker_hook_user = su;
    m->woz = wz;
    m->hook_fn = hf; m->hook_user = hku; m->trace_fn = tf;
    m->cpu.ctx = m; m->cpu.rd = mem_read; m->cpu.wr = mem_write;
}
