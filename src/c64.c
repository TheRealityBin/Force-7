#include "c64.h"
#include "font.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* Palette: measured VIC-II colours (Pepto's PAL measurements). */
static const uint32_t pal[16] = {
    0xff000000, 0xffffffff, 0xff68372b, 0xff70a4b2, 0xff6f3d86, 0xff588d43, 0xff352879, 0xffb8c76f,
    0xff6f4f25, 0xff433900, 0xff9a6759, 0xff444444, 0xff6c6c6c, 0xff9ad284, 0xff6c5eb5, 0xff959595};

static void logf_(c64 *m, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void logf_(c64 *m, const char *fmt, ...) {
    if (!m->log) return;
    char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    m->log(b);
}

/* ---------------- memory map ---------------- */
static inline int cfg(c64 *m) { return (m->port | ~m->ddr) & 7; }
static inline int hiram(c64 *m) { return cfg(m) & 2; }
static inline int loram(c64 *m) { return cfg(m) & 1; }
static inline int io_visible(c64 *m) { int c = cfg(m); return (c & 3) && (c & 4); }
static inline int char_visible(c64 *m) { int c = cfg(m); return (c & 3) && !(c & 4); }

static uint8_t vic_read(c64 *m, int r);
static void vic_write(c64 *m, int r, uint8_t v);
static uint8_t cia_read(c64 *m, c64_cia *c, int r, int which);
static void cia_write(c64 *m, c64_cia *c, int r, uint8_t v, int which);

static uint8_t kernal_byte(uint16_t a) {
    /* the HLE kernal image: only the hardware vectors are meaningful */
    switch (a) {
    case 0xfffa: return 0x43; case 0xfffb: return 0xfe;
    case 0xfffc: return 0xe2; case 0xfffd: return 0xfc;
    case 0xfffe: return 0x48; case 0xffff: return 0xff;
    }
    return 0x60;
}

static uint8_t mem_read(void *ctx, uint16_t a) {
    c64 *m = (c64 *)ctx;
    if (a < 2) return a ? (uint8_t)((m->port & m->ddr) | (~m->ddr & 0x17)) : m->ddr;
    if (a < 0xa000) return m->ram[a];
    if (a < 0xc000) return (loram(m) && hiram(m)) ? 0x60 : m->ram[a];
    if (a < 0xd000) return m->ram[a];
    if (a < 0xe000) {
        if (io_visible(m)) {
            if (a < 0xd400) return vic_read(m, a & 0x3f);
            if (a < 0xd800) return sid_read(&m->sid, a & 0x1f);
            if (a < 0xdc00) return (uint8_t)(m->color[a & 0x3ff] | 0xf0);
            if (a < 0xdd00) return cia_read(m, &m->cia1, a & 15, 1);
            if (a < 0xde00) return cia_read(m, &m->cia2, a & 15, 2);
            return 0xff;
        }
        if (char_visible(m)) return m->charrom[a & 0xfff];
        return m->ram[a];
    }
    return hiram(m) ? kernal_byte(a) : m->ram[a];
}

static void mem_write(void *ctx, uint16_t a, uint8_t v) {
    c64 *m = (c64 *)ctx;
    if (a < 2) { if (a) m->port = v; else m->ddr = v; m->ram[a] = v; return; }
    if (a >= 0xd000 && a < 0xe000 && io_visible(m)) {
        if (a < 0xd400) vic_write(m, a & 0x3f, v);
        else if (a < 0xd800) {
            int r = a & 0x1f;
            if (m->sid_hook) m->sid_hook(m->sid_hook_user, r, v, m->cpu.pc, m->cpu.cycles);
            sid_write(&m->sid, r, v);
        } else if (a < 0xdc00) m->color[a & 0x3ff] = v & 15;
        else if (a < 0xdd00) cia_write(m, &m->cia1, a & 15, v, 1);
        else if (a < 0xde00) cia_write(m, &m->cia2, a & 15, v, 2);
        return;
    }
    m->ram[a] = v;
}

/* VIC address space: 16K bank selected by CIA2 PA; char ROM shadows $1000-$1fff in banks 0/2 */
static inline uint16_t vic_bank(c64 *m) { return (uint16_t)((3 - ((m->cia2.pra | ~m->cia2.ddra) & 3)) << 14); }
static inline uint8_t vic_fetch(c64 *m, uint16_t a14) {
    uint16_t bank = vic_bank(m);
    a14 &= 0x3fff;
    if ((bank == 0x0000 || bank == 0x8000) && (a14 & 0x3000) == 0x1000) return m->charrom[a14 & 0xfff];
    return m->ram[bank | a14];
}

/* ---------------- interrupts ---------------- */
static void update_irq(c64 *m) {
    int vic_irq = (m->irq_flags & m->vic[0x1a] & 15) != 0;
    int cia_irq = (m->cia1.icr_data & 0x80) != 0;
    m->cpu.irq_line = (uint8_t)(vic_irq || cia_irq);
}
static void update_nmi(c64 *m) {
    int lvl = (m->cia2.icr_data & 0x80) || m->restore_pressed;
    if (lvl && !m->nmi_prev) m->cpu.nmi_edge = 1;
    m->nmi_prev = (uint8_t)lvl;
}

/* ---------------- VIC-II ---------------- */
static uint8_t vic_read(c64 *m, int r) {
    switch (r) {
    case 0x11: return (uint8_t)((m->vic[0x11] & 0x7f) | ((m->raster & 0x100) >> 1));
    case 0x12: return (uint8_t)m->raster;
    case 0x16: return m->vic[0x16] | 0xc0;
    case 0x18: return m->vic[0x18] | 0x01;
    case 0x19: return (uint8_t)(m->irq_flags | 0x70 | ((m->irq_flags & m->vic[0x1a] & 15) ? 0x80 : 0));
    case 0x1a: return m->vic[0x1a] | 0xf0;
    case 0x1e: { uint8_t v = m->vic[0x1e]; m->vic[0x1e] = 0; return v; }
    case 0x1f: { uint8_t v = m->vic[0x1f]; m->vic[0x1f] = 0; return v; }
    }
    if (r >= 0x20 && r <= 0x2e) return m->vic[r] | 0xf0;
    if (r > 0x2e) return 0xff;
    return m->vic[r];
}

static void vic_write(c64 *m, int r, uint8_t v) {
    switch (r) {
    case 0x11:
        m->vic[0x11] = v;
        m->raster_cmp = (uint16_t)((m->raster_cmp & 0xff) | ((v & 0x80) << 1));
        if (m->raster == m->raster_cmp) { m->irq_flags |= 1; update_irq(m); }
        return;
    case 0x12:
        m->raster_cmp = (uint16_t)((m->raster_cmp & 0x100) | v);
        if (m->raster == m->raster_cmp) { m->irq_flags |= 1; update_irq(m); }
        return;
    case 0x19: m->irq_flags &= (uint8_t)~(v & 15); update_irq(m); return;
    case 0x1a: m->vic[0x1a] = v & 15; update_irq(m); return;
    case 0x1e: case 0x1f: return;
    }
    if (r < 0x2f) m->vic[r] = v;
}

static void render_line(c64 *m, int line, int badline) {
    /* framebuffer line y corresponds to raster line (first visible = 16) */
    const int first = 16;
    int y = line - first;
    if (y < 0 || y >= C64_FB_H) y = -1;
    uint8_t *V = m->vic;
    uint8_t d011 = V[0x11], d016 = V[0x16], d018 = V[0x18];
    int ecm = d011 & 0x40, bmm = d011 & 0x20, mcm = d016 & 0x10;
    int xscroll = d016 & 7;
    uint16_t vm = (uint16_t)((d018 >> 4) << 10);
    uint16_t cb = (uint16_t)((d018 & 0x0e) << 10);
    /* line buffers: colour index and "foreground" mask, in VIC x coords (0..403) */
    static uint8_t col[512], fg[512], spr_at[512];
    uint8_t bg0 = V[0x21] & 15;
    for (int x = 0; x < 512; x++) { col[x] = bg0; fg[x] = 0; spr_at[x] = 0; }
    /* graphics: x=24 is first display pixel */
    if (m->display_state) {
        uint8_t *cdat = m->cdat, *ccol = m->ccol;
        if (badline) {
            for (int i = 0; i < 40; i++) {
                cdat[i] = vic_fetch(m, (uint16_t)(vm + ((m->vc_base + i) & 0x3ff)));
                ccol[i] = m->color[(m->vc_base + i) & 0x3ff];
            }
        }
        for (int i = 0; i < 40; i++) {
            uint8_t c = cdat[i], cc = ccol[i];
            uint8_t g;
            uint16_t vcx = (uint16_t)((m->vc_base + i) & 0x3ff);
            if (bmm) g = vic_fetch(m, (uint16_t)((cb & 0x2000) | (vcx << 3) | m->rc));
            else g = vic_fetch(m, (uint16_t)(cb | ((ecm ? (c & 0x3f) : c) << 3) | m->rc));
            int x0 = 24 + i * 8 + xscroll;
            if (!bmm && !ecm && !mcm) {
                for (int b = 0; b < 8; b++) { int on = (g >> (7 - b)) & 1; col[x0 + b] = on ? (cc & 15) : bg0; fg[x0 + b] = (uint8_t)on; }
            } else if (!bmm && !ecm && mcm) {
                if (cc & 8) {
                    uint8_t cl[4] = {bg0, (uint8_t)(V[0x22] & 15), (uint8_t)(V[0x23] & 15), (uint8_t)(cc & 7)};
                    for (int b = 0; b < 4; b++) { int p = (g >> (6 - b * 2)) & 3; col[x0 + b * 2] = col[x0 + b * 2 + 1] = cl[p]; fg[x0 + b * 2] = fg[x0 + b * 2 + 1] = (uint8_t)(p >> 1); }
                } else {
                    for (int b = 0; b < 8; b++) { int on = (g >> (7 - b)) & 1; col[x0 + b] = on ? (cc & 7) : bg0; fg[x0 + b] = (uint8_t)on; }
                }
            } else if (!bmm && ecm && !mcm) {
                uint8_t bgc = V[0x21 + (c >> 6)] & 15;
                for (int b = 0; b < 8; b++) { int on = (g >> (7 - b)) & 1; col[x0 + b] = on ? (cc & 15) : bgc; fg[x0 + b] = (uint8_t)on; }
            } else if (bmm && !ecm && !mcm) {
                for (int b = 0; b < 8; b++) { int on = (g >> (7 - b)) & 1; col[x0 + b] = on ? (c >> 4) : (c & 15); fg[x0 + b] = (uint8_t)on; }
            } else if (bmm && !ecm && mcm) {
                uint8_t cl[4] = {bg0, (uint8_t)(c >> 4), (uint8_t)(c & 15), (uint8_t)(cc & 15)};
                for (int b = 0; b < 4; b++) { int p = (g >> (6 - b * 2)) & 3; col[x0 + b * 2] = col[x0 + b * 2 + 1] = cl[p]; fg[x0 + b * 2] = fg[x0 + b * 2 + 1] = (uint8_t)(p >> 1); }
            } else {
                for (int b = 0; b < 8; b++) { col[x0 + b] = 0; fg[x0 + b] = 0; } /* invalid modes: black */
            }
        }
        for (int x = 24; x < 24 + xscroll; x++) { col[x] = bg0; fg[x] = 0; }
    } else {
        /* idle state: pattern from $3fff (or $39ff in ECM) in black */
        uint8_t g = vic_fetch(m, ecm ? 0x39ff : 0x3fff);
        for (int x = 24 + xscroll; x < 344 + xscroll; x++) { int on = (g >> (7 - ((x - 24 - xscroll) & 7))) & 1; col[x] = on ? 0 : bg0; fg[x] = (uint8_t)on; }
    }
    /* sprites (lowest number has highest priority -> draw 7..0) */
    uint8_t ss_coll = 0, sb_coll = 0;
    uint8_t enable = V[0x15];
    for (int n = 7; n >= 0; n--) {
        if (!m->sprite_active[n]) continue;
        uint8_t ptr = vic_fetch(m, (uint16_t)(vm + 0x3f8 + n));
        uint16_t base = (uint16_t)(ptr * 64 + m->sprite_row[n] * 3);
        uint32_t bits = ((uint32_t)vic_fetch(m, base) << 16) | ((uint32_t)vic_fetch(m, (uint16_t)(base + 1)) << 8) | vic_fetch(m, (uint16_t)(base + 2));
        int sx = V[n * 2] | ((V[0x10] >> n) & 1) << 8;
        int xexp = (V[0x1d] >> n) & 1, mc = (V[0x1c] >> n) & 1, behind = (V[0x1b] >> n) & 1;
        uint8_t scol = V[0x27 + n] & 15;
        int w = xexp ? 48 : 24;
        for (int px = 0; px < w; px++) {
            int bitpos = xexp ? px / 2 : px;
            int c;
            if (mc) { int pair = (int)((bits >> (22 - (bitpos & ~1))) & 3); if (!pair) continue; c = pair == 1 ? V[0x25] & 15 : pair == 2 ? scol : V[0x26] & 15; }
            else { if (!((bits >> (23 - bitpos)) & 1)) continue; c = scol; }
            int x = sx + px;
            if (sx >= 0x1f8) x -= 0x1f8; /* wrap (PAL: 504 positions) */
            if (x < 0 || x >= 512) continue;
            if (spr_at[x]) ss_coll |= (uint8_t)(spr_at[x] | (1 << n));
            spr_at[x] |= (uint8_t)(1 << n);
            if (fg[x]) sb_coll |= (uint8_t)(1 << n);
            if (!(behind && fg[x])) col[x] = (uint8_t)c;
        }
    }
    (void)enable;
    if (ss_coll) { if (!m->vic[0x1e]) { m->irq_flags |= 4; } m->vic[0x1e] |= ss_coll; }
    if (sb_coll) { if (!m->vic[0x1f]) { m->irq_flags |= 2; } m->vic[0x1f] |= sb_coll; }
    if (ss_coll || sb_coll) update_irq(m);
    /* borders */
    int csel = d016 & 8, rsel = d011 & 8;
    int top = rsel ? 51 : 55, bot = rsel ? 251 : 247;
    int left = csel ? 24 : 31, right = csel ? 344 : 335;
    uint8_t bc = V[0x20] & 15;
    if (line == bot) m->vborder = 1;
    if (line == top && (d011 & 0x10)) m->vborder = 0;
    int vborder = m->vborder;
    if (y < 0) return;
    uint32_t *o = &m->fb[y * C64_FB_W];
    /* framebuffer x=0 corresponds to VIC x = -8 (32 px border each side) */
    for (int fx = 0; fx < C64_FB_W; fx++) {
        int x = fx - 8;
        int c = (vborder || x < left || x >= right || x < 0) ? bc : col[x];
        o[fx] = pal[c & 15];
    }
}

/* ---------------- CIA ---------------- */
static uint8_t keyboard_rows(c64 *m, uint8_t pa) {
    uint8_t rows = 0xff;
    for (int c = 0; c < 8; c++) if (!(pa & (1 << c))) rows &= (uint8_t)~m->keymatrix[c];
    return rows;
}
static uint8_t keyboard_cols(c64 *m, uint8_t pb) {
    uint8_t cols = 0xff;
    for (int c = 0; c < 8; c++) if (m->keymatrix[c] & ~pb) cols &= (uint8_t)~(1 << c);
    return cols;
}
static uint8_t bcd_inc(uint8_t v) { v++; if ((v & 15) > 9) v = (uint8_t)((v & 0xf0) + 0x10); return v; }

static uint8_t cia_read(c64 *m, c64_cia *c, int r, int which) {
    switch (r) {
    case 0: {
        uint8_t v = (uint8_t)(c->pra | ~c->ddra);
        if (which == 1) {
            uint8_t pb = (uint8_t)(c->prb | ~c->ddrb);
            v &= keyboard_cols(m, pb);
            v &= (uint8_t)~(m->joy2 & 0x1f);
        }
        return v;
    }
    case 1: {
        uint8_t v = (uint8_t)(c->prb | ~c->ddrb);
        if (which == 1) {
            uint8_t pa = (uint8_t)(c->pra | ~c->ddra);
            pa &= (uint8_t)~(m->joy2 & 0x1f);
            v &= keyboard_rows(m, pa);
            v &= (uint8_t)~(m->joy1 & 0x1f);
        }
        return v;
    }
    case 2: return c->ddra;
    case 3: return c->ddrb;
    case 4: return (uint8_t)c->ta;
    case 5: return (uint8_t)(c->ta >> 8);
    case 6: return (uint8_t)c->tb;
    case 7: return (uint8_t)(c->tb >> 8);
    case 8: { uint8_t v = c->tod_latched ? c->tod_latch[0] : c->tod[0]; c->tod_latched = 0; return v; }
    case 9: return c->tod_latched ? c->tod_latch[1] : c->tod[1];
    case 10: return c->tod_latched ? c->tod_latch[2] : c->tod[2];
    case 11: memcpy(c->tod_latch, c->tod, 4); c->tod_latched = 1; return c->tod[3];
    case 13: { uint8_t v = c->icr_data; c->icr_data = 0; if (which == 1) update_irq(m); else update_nmi(m); return v; }
    case 14: return c->cra & 0xef;
    case 15: return c->crb & 0xef;
    }
    return 0xff;
}

static void cia_write(c64 *m, c64_cia *c, int r, uint8_t v, int which) {
    switch (r) {
    case 0: c->pra = v; break;
    case 1: c->prb = v; break;
    case 2: c->ddra = v; break;
    case 3: c->ddrb = v; break;
    case 4: c->ta_latch = (uint16_t)((c->ta_latch & 0xff00) | v); break;
    case 5: c->ta_latch = (uint16_t)((c->ta_latch & 0xff) | (v << 8)); if (!(c->cra & 1)) c->ta = c->ta_latch; break;
    case 6: c->tb_latch = (uint16_t)((c->tb_latch & 0xff00) | v); break;
    case 7: c->tb_latch = (uint16_t)((c->tb_latch & 0xff) | (v << 8)); if (!(c->crb & 1)) c->tb = c->tb_latch; break;
    case 8: if (c->crb & 0x80) c->tod_alarm[0] = v & 15; else { c->tod[0] = v & 15; c->tod_stopped = 0; } break;
    case 9: if (c->crb & 0x80) c->tod_alarm[1] = v & 0x7f; else c->tod[1] = v & 0x7f; break;
    case 10: if (c->crb & 0x80) c->tod_alarm[2] = v & 0x7f; else c->tod[2] = v & 0x7f; break;
    case 11: if (c->crb & 0x80) c->tod_alarm[3] = v & 0x9f; else { c->tod[3] = v & 0x9f; c->tod_stopped = 1; } break;
    case 13:
        if (v & 0x80) c->icr_mask |= v & 0x1f; else c->icr_mask &= (uint8_t)~(v & 0x1f);
        if (c->icr_data & c->icr_mask & 0x1f) c->icr_data |= 0x80;
        if (which == 1) update_irq(m); else update_nmi(m);
        break;
    case 14: if (v & 0x10) c->ta = c->ta_latch; c->cra = v & 0xef; break;
    case 15: if (v & 0x10) c->tb = c->tb_latch; c->crb = v & 0xef; break;
    }
}

static void cia_clock(c64 *m, c64_cia *c, int cyc, int which) {
    int irq = 0;
    int ta_under = 0;
    if (c->cra & 1) {
        if (!(c->cra & 0x20)) {
            int t = (int)c->ta - cyc;
            while (t < 0) {
                ta_under++;
                c->icr_data |= 1;
                irq = 1;
                if (c->cra & 8) { c->cra &= 0xfe; t = c->ta_latch; break; }
                t += c->ta_latch + 1;
            }
            c->ta = (uint16_t)t;
        }
    }
    if (c->crb & 1) {
        int mode = (c->crb >> 5) & 3;
        int dec = mode == 0 ? cyc : (mode == 2 || mode == 3) ? ta_under : 0;
        if (dec) {
            int t = (int)c->tb - dec;
            while (t < 0) {
                c->icr_data |= 2; irq = 1;
                if (c->crb & 8) { c->crb &= 0xfe; t = c->tb_latch; break; }
                t += c->tb_latch + 1;
            }
            c->tb = (uint16_t)t;
        }
    }
    if (irq) {
        if (c->icr_data & c->icr_mask & 0x1f) c->icr_data |= 0x80;
        if (which == 1) update_irq(m); else update_nmi(m);
    }
}

static void cia_tod_tick(c64 *m, c64_cia *c, int which) {
    if (c->tod_stopped) return;
    c->tod[0]++;
    if (c->tod[0] > 9) {
        c->tod[0] = 0; c->tod[1] = bcd_inc(c->tod[1]);
        if (c->tod[1] > 0x59) {
            c->tod[1] = 0; c->tod[2] = bcd_inc(c->tod[2]);
            if (c->tod[2] > 0x59) {
                c->tod[2] = 0;
                uint8_t h = c->tod[3] & 0x1f, pm = c->tod[3] & 0x80;
                h = bcd_inc(h);
                if (h == 0x12) pm ^= 0x80;
                if (h == 0x13) h = 1;
                c->tod[3] = (uint8_t)(h | pm);
            }
        }
    }
    if (!memcmp(c->tod, c->tod_alarm, 4)) {
        c->icr_data |= 4;
        if (c->icr_mask & 4) c->icr_data |= 0x80;
        if (which == 1) update_irq(m); else update_nmi(m);
    }
}

/* ---------------- KERNAL HLE ---------------- */
static void push(c64 *m, uint8_t v) { mem_write(m, (uint16_t)(0x100 | m->cpu.s--), v); }
static uint8_t pull(c64 *m) { return mem_read(m, (uint16_t)(0x100 | ++m->cpu.s)); }
static void do_rts(c64 *m) { uint16_t l = pull(m); uint16_t h = pull(m); m->cpu.pc = (uint16_t)(((h << 8) | l) + 1); }
static void do_rti(c64 *m) { m->cpu.p = (uint8_t)((pull(m) & ~FB) | FU); uint16_t l = pull(m); uint16_t h = pull(m); m->cpu.pc = (uint16_t)((h << 8) | l); }
static void irq_exit(c64 *m) { m->cpu.y = pull(m); m->cpu.x = pull(m); m->cpu.a = pull(m); do_rti(m); }
static uint16_t vec(c64 *m, uint16_t a) { return (uint16_t)(m->ram[a] | (m->ram[a + 1] << 8)); }

static const uint8_t petscii_unshifted[64] = {
    0x14, 0x0d, 0x1d, 0x88, 0x85, 0x86, 0x87, 0x11, '3', 'W', 'A', '4', 'Z', 'S', 'E', 0,
    '5', 'R', 'D', '6', 'C', 'F', 'T', 'X', '7', 'Y', 'G', '8', 'B', 'H', 'U', 'V',
    '9', 'I', 'J', '0', 'M', 'K', 'O', 'N', '+', 'P', 'L', '-', '.', ':', '@', ',',
    0x5c, '*', ';', 0x13, 0, '=', 0x5e, '/', '1', 0x5f, 0, '2', ' ', 0, 'Q', 0x03};
static const uint8_t petscii_shifted[64] = {
    0x94, 0x8d, 0x9d, 0x8c, 0x89, 0x8a, 0x8b, 0x91, '#', 0xd7, 0xc1, '$', 0xda, 0xd3, 0xc5, 0,
    '%', 0xd2, 0xc4, '&', 0xc3, 0xc6, 0xd4, 0xd8, '\'', 0xd9, 0xc7, '(', 0xc2, 0xc8, 0xd5, 0xd6,
    ')', 0xc9, 0xca, '0', 0xcd, 0xcb, 0xcf, 0xce, 0xdb, 0xd0, 0xcc, 0xdd, '>', '[', 0xba, '<',
    0xa9, 0xc0, ']', 0x93, 0, '=', 0xde, '?', '!', 0x5f, 0, '"', 0xa0, 0, 0xd1, 0x83};

static void kernal_scnkey(c64 *m) {
    int code = 64;
    uint8_t shift = 0;
    for (int c = 0; c < 8; c++) for (int r = 0; r < 8; r++) {
        if (!(m->keymatrix[c] & (1 << r))) continue;
        int k = c * 8 + r;
        if (k == CK_LSHIFT || k == CK_RSHIFT) { shift |= 1; continue; }
        if (k == CK_CBM) { shift |= 2; continue; }
        if (k == CK_CTRL) { shift |= 4; continue; }
        code = k;
    }
    m->ram[0x28e] = m->ram[0x28d]; /* last shift pattern (games read this) */
    m->ram[0x28d] = shift;
    m->ram[0xcb] = (uint8_t)code;
    if (code != 64 && code != m->last_scan_code) {
        uint8_t ch = (shift & 1) ? petscii_shifted[code] : petscii_unshifted[code];
        uint8_t n = m->ram[0xc6];
        if (ch && n < 10) { m->ram[0x277 + n] = ch; m->ram[0xc6] = (uint8_t)(n + 1); }
    }
    m->last_scan_code = (uint8_t)code;
    m->ram[0xc5] = (uint8_t)code;
    m->ram[0x91] = (m->keymatrix[7] & 0x80) ? 0x7f : 0xff; /* STOP flag */
}

static void kernal_udtim(c64 *m) {
    if (!++m->ram[0xa2]) if (!++m->ram[0xa1]) ++m->ram[0xa0];
    if (m->ram[0xa0] == 0x4f && m->ram[0xa1] == 0x1a && m->ram[0xa2] == 0x01) m->ram[0xa0] = m->ram[0xa1] = m->ram[0xa2] = 0;
    m->ram[0x91] = (m->keymatrix[7] & 0x80) ? 0x7f : 0xff;
}

static void screen_clear(c64 *m) {
    uint16_t scr = (uint16_t)(m->ram[0x288] << 8);
    for (int i = 0; i < 1000; i++) { m->ram[(uint16_t)(scr + i)] = 0x20; m->color[i] = m->ram[0x286] & 15; }
    m->ram[0xd3] = 0; m->ram[0xd6] = 0;
}

static uint8_t petscii_to_screen(uint8_t c) {
    if (c < 0x20) return c | 0x80;
    if (c < 0x40) return c;
    if (c < 0x60) return c - 0x40;
    if (c < 0x80) return c - 0x20;
    if (c < 0xa0) return c | 0x40;
    if (c < 0xc0) return c - 0x40;
    if (c < 0xff) return c - 0x80;
    return 0x5e;
}

static void kernal_chrout(c64 *m, uint8_t ch) {
    static const uint8_t colcodes[16] = {0x90, 0x05, 0x1c, 0x9f, 0x9c, 0x1e, 0x1f, 0x9e, 0x81, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b};
    uint16_t scr = (uint16_t)(m->ram[0x288] << 8);
    uint8_t *col = &m->ram[0xd3], *row = &m->ram[0xd6];
    for (int i = 0; i < 16; i++) if (colcodes[i] == ch) { m->ram[0x286] = (uint8_t)i; return; }
    switch (ch) {
    case 0x93: screen_clear(m); return;
    case 0x13: *col = 0; *row = 0; return;
    case 0x0d: case 0x8d: *col = 0; (*row)++; m->ram[0xc7] = 0; break;
    case 0x11: (*row)++; break;
    case 0x91: if (*row) (*row)--; return;
    case 0x1d: if (++*col >= 40) { *col = 0; (*row)++; } break;
    case 0x9d: if (*col) (*col)--; return;
    case 0x12: m->ram[0xc7] = 1; return;
    case 0x92: m->ram[0xc7] = 0; return;
    case 0x0e: m->vic[0x18] |= 2; return;
    case 0x8e: m->vic[0x18] &= (uint8_t)~2; return;
    case 0x14: if (*col) { (*col)--; m->ram[(uint16_t)(scr + *row * 40 + *col)] = 0x20; } return;
    default: {
        if ((ch & 0x7f) < 0x20) return;
        uint8_t sc = petscii_to_screen(ch);
        if (m->ram[0xc7]) sc |= 0x80;
        int off = *row * 40 + *col;
        if (off < 1000) { m->ram[(uint16_t)(scr + off)] = sc; m->color[off] = m->ram[0x286] & 15; }
        if (++*col >= 40) { *col = 0; (*row)++; }
    }
    }
    if (*row >= 25) { /* scroll */
        memmove(&m->ram[scr], &m->ram[scr + 40], 960);
        memmove(&m->color[0], &m->color[40], 960);
        for (int i = 960; i < 1000; i++) { m->ram[(uint16_t)(scr + i)] = 0x20; m->color[i] = m->ram[0x286] & 15; }
        *row = 24;
    }
}

static void kernal_restor(c64 *m) {
    static const uint16_t v[16] = {0xea31, 0xfe66, 0xfe47, 0xf34a, 0xf291, 0xf20e, 0xf250, 0xf333, 0xf157, 0xf1ca, 0xf6ed, 0xf13e, 0xf32f, 0xfe66, 0xf4a5, 0xf5ed};
    for (int i = 0; i < 16; i++) { m->ram[0x314 + i * 2] = (uint8_t)v[i]; m->ram[0x315 + i * 2] = (uint8_t)(v[i] >> 8); }
}

static void kernal_ioinit(c64 *m) {
    cia_write(m, &m->cia1, 13, 0x7f, 1); cia_write(m, &m->cia2, 13, 0x7f, 2);
    cia_write(m, &m->cia1, 0, 0x7f, 1);
    cia_write(m, &m->cia1, 14, 0x08, 1); cia_write(m, &m->cia2, 14, 0x08, 2);
    cia_write(m, &m->cia1, 15, 0x08, 1); cia_write(m, &m->cia2, 15, 0x08, 2);
    cia_write(m, &m->cia1, 2, 0xff, 1); cia_write(m, &m->cia1, 3, 0x00, 1);
    cia_write(m, &m->cia2, 0, 0x07, 2); cia_write(m, &m->cia2, 2, 0x3f, 2); cia_write(m, &m->cia2, 3, 0x00, 2);
    m->port = 0xe7; m->ddr = 0x2f;
    uint16_t t = m->ntsc ? 0x4295 : 0x4025;
    cia_write(m, &m->cia1, 4, (uint8_t)t, 1); cia_write(m, &m->cia1, 5, (uint8_t)(t >> 8), 1);
    cia_write(m, &m->cia1, 13, 0x81, 1);
    cia_write(m, &m->cia1, 14, 0x11, 1);
}

static void kernal_cint(c64 *m) {
    static const uint8_t vicinit[47] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x9b, 0x37, 0, 0, 0, 0x08, 0, 0x14, 0x0f, 0, 0, 0, 0, 0, 0,
                                        0x0e, 0x06, 0x01, 0x02, 0x03, 0x04, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x4c};
    for (int i = 0; i < 47; i++) vic_write(m, i, vicinit[i]);
    m->vic[0x19] = 0;
    m->irq_flags = 0; update_irq(m);
    m->ram[0x288] = 0x04; m->ram[0x286] = 0x0e; m->ram[0x289] = 10; m->ram[0xc6] = 0;
    m->ram[0x28a] = 0; m->ram[0xcc] = 1;
    screen_clear(m);
}

/* returns 1 if pc was handled */
static int kernal_hle(c64 *m) {
    cpu6502 *c = &m->cpu;
    uint16_t pc = c->pc;
    switch (pc) {
    case 0xff48: { /* IRQ/BRK entry */
        push(m, c->a); push(m, c->x); push(m, c->y);
        uint8_t p = m->ram[0x100 + (uint8_t)(c->s + 4)];
        c->pc = (p & FB) ? vec(m, 0x316) : vec(m, 0x314);
        c->cycles += 29;
        return 1;
    }
    case 0xea31: /* default IRQ: clock, keyboard */
        kernal_udtim(m); kernal_scnkey(m);
        cia_read(m, &m->cia1, 13, 1);
        irq_exit(m); c->cycles += 400; return 1;
    case 0xea7e: cia_read(m, &m->cia1, 13, 1); irq_exit(m); return 1;
    case 0xea81: case 0xfebc: irq_exit(m); return 1;
    case 0xfe43: c->p |= FI; c->pc = vec(m, 0x318); return 1; /* NMI entry */
    case 0xfe47: case 0xfe66:
        push(m, c->a); push(m, c->x); push(m, c->y);
        cia_read(m, &m->cia2, 13, 2);
        irq_exit(m); return 1;
    case 0xff9f: case 0xea87: kernal_scnkey(m); break;
    case 0xffea: kernal_udtim(m); break;
    case 0xffe4: case 0xffcf: case 0xe5b4: { /* GETIN / CHRIN (keyboard) */
        uint8_t n = m->ram[0xc6];
        if (n) { c->a = m->ram[0x277]; memmove(&m->ram[0x277], &m->ram[0x278], 9); m->ram[0xc6] = (uint8_t)(n - 1); }
        else c->a = 0;
        c->p = (uint8_t)((c->p & ~(FZ | FN | FC)) | (c->a ? 0 : FZ) | (c->a & 0x80));
    } break;
    case 0xffd2: case 0xe716: kernal_chrout(m, c->a); c->p &= ~FC; break;
    case 0xffe1: /* STOP */
        if (m->keymatrix[7] & 0x80) { c->p |= FZ; } else c->p &= ~FZ;
        break;
    case 0xffde: c->a = m->ram[0xa2]; c->x = m->ram[0xa1]; c->y = m->ram[0xa0]; break;
    case 0xffdb: m->ram[0xa2] = c->a; m->ram[0xa1] = c->x; m->ram[0xa0] = c->y; break;
    case 0xff81: kernal_cint(m); break;
    case 0xe518: case 0xff5b: kernal_cint(m); break;
    case 0xff84: case 0xfda3: kernal_ioinit(m); break;
    case 0xfddd: { uint16_t t = m->ntsc ? 0x4295 : 0x4025; cia_write(m, &m->cia1, 4, (uint8_t)t, 1); cia_write(m, &m->cia1, 5, (uint8_t)(t >> 8), 1); cia_write(m, &m->cia1, 13, 0x81, 1); cia_write(m, &m->cia1, 14, 0x11, 1); } break;
    case 0xff8a: case 0xfd15: kernal_restor(m); break;
    case 0xe544: screen_clear(m); break;
    case 0xe566: m->ram[0xd3] = 0; m->ram[0xd6] = 0; break;
    case 0xfff0: case 0xe50a:
        if (c->p & FC) { c->x = m->ram[0xd6]; c->y = m->ram[0xd3]; }
        else { m->ram[0xd6] = c->x; m->ram[0xd3] = c->y; }
        break;
    case 0xff90: m->ram[0x9d] = c->a; break;
    case 0xffcc: case 0xffe7: case 0xffc3: case 0xffc0: case 0xffc6: case 0xffc9: case 0xffba: case 0xffbd: case 0xff93: case 0xff96:
    case 0xffa5: case 0xffa8: case 0xffab: case 0xffae: case 0xffb1: case 0xffb4: break;
    case 0xffd5: case 0xffd8: c->p |= FC; c->a = 5; break; /* LOAD/SAVE: device not present */
    case 0xfce2: logf_(m, "game reset via KERNAL"); c->pc = 0x1200; return 1;
    default: {
        int known = 0;
        for (int i = 0; i < m->n_unknown; i++) if (m->unknown_rom_calls[i] == pc) known = 1;
        if (!known && m->n_unknown < 64) { m->unknown_rom_calls[m->n_unknown++] = pc; logf_(m, "unhandled ROM call $%04x (from stack %02x%02x)", pc, m->ram[0x102 + c->s], m->ram[0x101 + c->s]); }
    } break;
    }
    do_rts(m);
    c->cycles += 12;
    return 1;
}

/* BASIC HLE: only what a "10 SYS nnnn" loader needs (RUN of the program in memory) */
static void basic_hle(c64 *m) {
    cpu6502 *c = &m->cpu;
    switch (c->pc) {
    case 0xa7ae: case 0xa871: case 0xa7e4: { /* NEWSTT / RUN: execute first line of program at $0801 */
        int i, sys = -1;
        for (i = 0x805; i < 0x880; i++) {
            if (m->ram[i] == 0x9e) {
                int j = i + 1, v = 0, d = 0;
                while (m->ram[j] == ' ' || m->ram[j] == '(') j++;
                while (m->ram[j] >= '0' && m->ram[j] <= '9') { v = v * 10 + m->ram[j] - '0'; j++; d++; }
                if (d) sys = v;
                break;
            }
            if (m->ram[i] == 0) break;
        }
        if (sys < 0) { logf_(m, "BASIC program without SYS - cannot run"); c->jammed = 1; return; }
        logf_(m, "BASIC RUN -> SYS %d", sys);
        /* like BASIC's SYS: return address $E147 on the stack (some loaders read it), registers from $030C-$030F */
        c->s = 0xfa;
        push(m, 0xe1); push(m, 0x46);
        c->a = m->ram[0x30c]; c->x = m->ram[0x30d]; c->y = m->ram[0x30e];
        c->pc = (uint16_t)sys; c->cycles += 50;
        return;
    }
    case 0xa68e: case 0xa659: case 0xa533: case 0xa660: break;
    default: logf_(m, "BASIC ROM call $%04x", c->pc); break;
    }
    do_rts(m); c->cycles += 12;
}

/* Replacement character ROM built from the recomp's own font (no Commodore ROM is used).
   Keeps ROM-font screens (crack intros, trainer menus, doc readers, loaders) readable. */
static void build_charrom(uint8_t *rom) {
    memset(rom, 0, 4096);
    for (int set = 0; set < 2; set++) {
        uint8_t *base = rom + set * 2048;
        for (int c = 0; c < 128; c++) {
            const unsigned char *g = NULL;
            unsigned char tmp[8] = {0};
            if (c == 0) g = font5x7['@' - 0x20];
            else if (c <= 26) g = set ? font5x7_lower[c - 1] : font5x7['A' - 0x20 + c - 1];
            else if (c == 27) g = font5x7['[' - 0x20];
            else if (c == 28) g = font5x7['#' - 0x20];
            else if (c == 29) g = font5x7[']' - 0x20];
            else if (c == 30) g = font5x7['^' - 0x20];
            else if (c == 31) g = font5x7['<' - 0x20];
            else if (c < 64) g = font5x7[c - 0x20];
            else if (set && c >= 65 && c <= 90) g = font5x7['A' - 0x20 + c - 65];
            else if (c == 64 || c == 67 || c == 96 + 3) { tmp[3] = 0xff; g = tmp; }          /* horizontal line */
            else if (c == 66 || c == 93 || c == 125) { for (int r = 0; r < 8; r++) tmp[r] = 0x18; g = tmp; } /* vertical line */
            else if (c == 102 || c == 94 + 0) { for (int r = 0; r < 8; r++) tmp[r] = (r & 1) ? 0xaa : 0x55; g = tmp; } /* checker */
            else if (c == 96 || c == 32 + 64) g = font5x7[0];
            else if (c >= 97 && c <= 127) { /* block graphics: approximate with partial blocks */
                if (c == 97) for (int r = 0; r < 8; r++) tmp[r] = 0xf0;
                else if (c == 98) for (int r = 4; r < 8; r++) tmp[r] = 0xff;
                else if (c == 99) tmp[0] = 0xff;
                else if (c == 100) tmp[7] = 0xff;
                else if (c == 101) for (int r = 0; r < 8; r++) tmp[r] = 0x80;
                else if (c == 103) for (int r = 0; r < 8; r++) tmp[r] = 0x01;
                else if (c == 111) for (int r = 6; r < 8; r++) tmp[r] = 0xff;
                else if (c == 116) for (int r = 0; r < 8; r++) tmp[r] = 0xc0;
                else if (c == 117) for (int r = 0; r < 8; r++) tmp[r] = 0xe0;
                else if (c == 118) for (int r = 0; r < 8; r++) tmp[r] = 0x07;
                else if (c == 119) for (int r = 0; r < 2; r++) tmp[r] = 0xff;
                else if (c == 120) for (int r = 0; r < 3; r++) tmp[r] = 0xff;
                else if (c == 121) for (int r = 5; r < 8; r++) tmp[r] = 0xff;
                else if (c == 123) { for (int r = 4; r < 8; r++) tmp[r] = 0x0f; }
                else if (c == 124) { for (int r = 0; r < 4; r++) tmp[r] = 0xf0; }
                else if (c == 126) { for (int r = 0; r < 4; r++) tmp[r] = 0x0f; }
                else if (c == 127) { for (int r = 0; r < 4; r++) tmp[r] = 0xf0; for (int r = 4; r < 8; r++) tmp[r] = 0x0f; }
                g = tmp;
            } else g = tmp;
            for (int r = 0; r < 8; r++) { base[c * 8 + r] = g[r]; base[(c + 128) * 8 + r] = (uint8_t)~g[r]; }
        }
    }
}

/* ---------------- top level ---------------- */
void c64_init(c64 *m, int ntsc, double audio_rate) {
    float *sb = m->sid.out; int sc = m->sid.out_cap;
    uint8_t cr[4096]; memcpy(cr, m->charrom, 4096);
    void (*lg)(const char *) = m->log;
    memset(m, 0, sizeof *m);
    memcpy(m->charrom, cr, 4096);
    build_charrom(m->charrom);
    m->log = lg;
    m->sid.out = sb; m->sid.out_cap = sc;
    m->ntsc = ntsc;
    m->lines = ntsc ? 263 : 312;
    m->cycles_per_line = ntsc ? 65 : 63;
    sid_init(&m->sid, ntsc ? 1022727.0 : 985248.0, audio_rate, 0);
    m->cpu.ctx = m; m->cpu.rd = mem_read; m->cpu.wr = mem_write;
    m->port = 0x37; m->ddr = 0x2f;
    m->last_scan_code = 64;
    for (int i = 0; i < 65536; i++) m->ram[i] = (i & 0x40) ? 0xff : 0x00; /* power-on pattern */
    m->cia1.ddra = 0; m->cia2.ddra = 0x3f; m->cia2.pra = 0x07;
    m->cia1.tod_stopped = m->cia2.tod_stopped = 0;
    kernal_ioinit(m);
    kernal_restor(m);
    kernal_cint(m);
    m->cpu.s = 0xfd; m->cpu.p = FU | FI;
}

int c64_load_prg(c64 *m, const uint8_t *data, int len, int has_load_addr, uint16_t addr) {
    if (has_load_addr) { if (len < 2) return -1; addr = (uint16_t)(data[0] | (data[1] << 8)); data += 2; len -= 2; }
    if (addr + len > 65536) len = 65536 - addr;
    memcpy(&m->ram[addr], data, (size_t)len);
    return addr + len;
}

void c64_start_basic_sys(c64 *m, uint16_t addr, uint16_t end) {
    m->ram[0x2b] = 0x01; m->ram[0x2c] = 0x08;
    for (int k = 0x2d; k < 0x33; k += 2) { m->ram[k] = (uint8_t)end; m->ram[k + 1] = (uint8_t)(end >> 8); }
    m->ram[0xae] = (uint8_t)end; m->ram[0xaf] = (uint8_t)(end >> 8);
    m->ram[0x37] = 0x00; m->ram[0x38] = 0xa0;
    /* return address into BASIC's SYS (never used by this game) */
    m->cpu.s = 0xfa;
    m->cpu.pc = addr;
    m->cpu.p = FU;
}

void c64_key(c64 *m, int code, int down) {
    if (code < 0 || code > 63) return;
    if (down) m->keymatrix[code >> 3] |= (uint8_t)(1 << (code & 7));
    else m->keymatrix[code >> 3] &= (uint8_t)~(1 << (code & 7));
}

static void line_start(c64 *m) {
    uint16_t r = m->raster;
    if (r == 0x30) m->den_latch = (m->vic[0x11] & 0x10) != 0;
    int badline = m->den_latch && r >= 0x30 && r <= 0xf7 && (r & 7) == (m->vic[0x11] & 7);
    if (r == 0) m->vc_base = 0;
    if (badline) { m->display_state = 1; m->rc = 0; }
    /* sprite DMA for this line */
    int dma = 0;
    for (int n = 0; n < 8; n++) {
        int en = (m->vic[0x15] >> n) & 1;
        int sy = m->vic[1 + n * 2];
        int yexp = (m->vic[0x17] >> n) & 1;
        int h = yexp ? 42 : 21;
        int off = (int)(uint8_t)(r - sy);
        if (en && (r & 0xff) == sy && !m->sprite_active[n] && r < 0x100 + 0x38) { m->sprite_active[n] = 1; }
        if (en && off >= 0 && off < h && ((r >= (unsigned)sy) || (sy > 0xe0 && r < 0x40))) {
            m->sprite_active[n] = 1; m->sprite_row[n] = (uint8_t)(yexp ? off / 2 : off); dma++;
        } else m->sprite_active[n] = 0;
        if (!en) m->sprite_active[n] = 0;
    }
    render_line(m, r, badline);
    m->stall += (badline ? 40 : 0) + dma * 2;
    /* end-of-line counter update (done here for simplicity) */
    if (m->display_state) {
        if (m->rc == 7) { m->vc_base = (uint16_t)((m->vc_base + 40) & 0x3ff); if (!(m->den_latch && r + 1 <= 0xf7 && ((r + 1) & 7) == (m->vic[0x11] & 7))) m->display_state = 0; }
        m->rc = (uint8_t)((m->rc + 1) & 7);
    }
}

void c64_run_frame(c64 *m) {
    cpu6502 *c = &m->cpu;
    int cpl = m->cycles_per_line;
    for (int line = 0; line < m->lines; line++) {
        m->raster = (uint16_t)line;
        if (m->raster == m->raster_cmp) { m->irq_flags |= 1; update_irq(m); }
        int budget = cpl;
        int rendered = 0;
        while (budget > 0) {
            if (!rendered && budget <= cpl - 12) { line_start(m); rendered = 1; }
            int cyc;
            if (m->stall > 0) { cyc = m->stall > budget ? budget : m->stall; m->stall -= cyc; c->cycles += (uint64_t)cyc; }
            else {
                uint64_t before = c->cycles;
                if (m->n_bp) for (int i = 0; i < m->n_bp; i++) if (c->pc == m->bp_from[i]) { if (m->log) logf_(m, "patch $%04x -> $%04x", m->bp_from[i], m->bp_to[i]); c->pc = m->bp_to[i]; }
                if (m->watch_pc && c->pc == m->watch_pc) m->watch_hit = 1;
                if (m->n_hook) for (int i = 0; i < m->n_hook; i++) if (c->pc == m->hook_pc[i]) m->hook_fn(m->hook_user, i);
                if (m->trace_fn) m->trace_fn(m->hook_user, c->pc);
                if (hiram(m) && c->pc >= 0xe000 && !(c->nmi_edge) && !(c->irq_line && !(c->p & FI))) kernal_hle(m);
                else if (loram(m) && hiram(m) && c->pc >= 0xa000 && c->pc < 0xc000) basic_hle(m);
                else { if (m->trace_pages) { static uint8_t seen[256]; if (!seen[c->pc >> 8]) { seen[c->pc >> 8] = 1; logf_(m, "page %04x frame %llu port %02x", c->pc, (unsigned long long)m->frame, m->port); } } cpu_step(c); }
                cyc = (int)(c->cycles - before);
                if (cyc <= 0) cyc = 1;
            }
            budget -= cyc;
            cia_clock(m, &m->cia1, cyc, 1);
            cia_clock(m, &m->cia2, cyc, 2);
            sid_clock(&m->sid, cyc);
        }
        if (!rendered) line_start(m);
    }
    m->frame++;
    /* TOD runs from 50/60 Hz mains; tick every 5 (PAL) / 6 (NTSC) frames = 1/10 s */
    if (m->frame % (m->ntsc ? 6 : 5) == 0) { cia_tod_tick(m, &m->cia1, 1); cia_tod_tick(m, &m->cia2, 2); }
    update_nmi(m);
}

#include <stddef.h>
size_t c64_state_size(void) { return offsetof(c64, fb); }
void c64_save_state(const c64 *m, uint8_t *buf) { memcpy(buf, m, offsetof(c64, fb)); }
void c64_load_state(c64 *m, const uint8_t *buf) {
    sid_hook_fn h = m->sid_hook; void *hu = m->sid_hook_user; void (*lg)(const char *) = m->log;
    void (*hf)(void *, int) = m->hook_fn; void *hku = m->hook_user; void (*tf)(void *, uint16_t) = m->trace_fn;
    float *sb = m->sid.out; int sc = m->sid.out_cap, sl = m->sid.out_len;
    memcpy(m, buf, offsetof(c64, fb));
    m->sid_hook = h; m->sid_hook_user = hu; m->log = lg;
    m->hook_fn = hf; m->hook_user = hku; m->trace_fn = tf;
    m->sid.out = sb; m->sid.out_cap = sc; m->sid.out_len = sl;
    m->cpu.ctx = m; m->cpu.rd = mem_read; m->cpu.wr = mem_write;
}
