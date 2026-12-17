#include "sidecar.h"
#include "media.h"
#include <stdlib.h>
#include <string.h>

#define STOP_PC 0x0002   /* never executed: calls return here */

static void push(c64 *m, uint8_t v) { m->ram[0x100 | m->cpu.s--] = v; }

/* run the CPU until it reaches STOP_PC (or a safety limit) */
static void run_until_stop(c64 *m) {
    cpu6502 *c = &m->cpu;
    c->irq_line = 0; c->nmi_edge = 0;
    for (int i = 0; i < 200000 && c->pc != STOP_PC && !c->jammed; i++) cpu_step(c);
    c->jammed = 0;
}
static void call_jsr(c64 *m, uint16_t addr, uint8_t a, uint8_t x, uint8_t y) {
    cpu6502 *c = &m->cpu;
    c->s = 0xf0;
    push(m, (STOP_PC - 1) >> 8); push(m, (STOP_PC - 1) & 0xff);
    c->a = a; c->x = x; c->y = y; c->p = FU | FI; c->pc = addr;
    run_until_stop(m);
}
/* enter code that ends like a KERNAL-style IRQ handler (PLA TAY PLA TAX PLA RTI) */
static void call_irq(c64 *m, uint16_t addr, uint8_t y) {
    cpu6502 *c = &m->cpu;
    c->s = 0xf0;
    push(m, STOP_PC >> 8); push(m, STOP_PC & 0xff); push(m, FU | FI);
    push(m, 0); push(m, 0); push(m, 0);
    c->a = 0; c->x = 0; c->y = y; c->p = FU | FI; c->pc = addr;
    run_until_stop(m);
}

int sidecar_init(sidecar *s, const uint8_t *prg, size_t len, uint16_t sys, uint16_t skip_from, uint16_t skip_to,
                 uint16_t skip2_from, uint16_t skip2_to, uint16_t entry, int sid8580) {
    memset(s, 0, sizeof *s);
    s->m = (c64 *)calloc(1, sizeof(c64));
    c64 *m = s->m;
    c64_init(m, 0, 44100);
    int end = c64_load_prg(m, prg, (int)len, 1, 0);
    c64_start_basic_sys(m, sys, (uint16_t)end);
    if (skip_from) { m->bp_from[m->n_bp] = skip_from; m->bp_to[m->n_bp] = skip_to; m->n_bp++; }
    if (skip2_from) { m->bp_from[m->n_bp] = skip2_from; m->bp_to[m->n_bp] = skip2_to; m->n_bp++; }
    m->watch_pc = entry;
    int f;
    for (f = 0; f < 3000 && !m->watch_hit; f++) { m->sid.out_len = 0; c64_run_frame(m); }
    if (!m->watch_hit) { free(s->m); s->m = NULL; return -1; }
    for (int i = 0; i < 250; i++) { m->sid.out_len = 0; c64_run_frame(m); } /* let the game set up music */
    m->sid.out_len = 0;
    m->sid.model8580 = sid8580;
    m->port = 0x35; /* game runs with ROMs banked out, I/O in */
    s->ok = 1;
    s->music_on = 1;
    return 0;
}

void sidecar_free(sidecar *s) { free(s->m); s->m = NULL; s->ok = 0; }

void sidecar_event(sidecar *s, int kind, int param) {
    if (!s->ok) return;
    c64 *m = s->m;
    switch (kind) {
    case SC_SHOT: call_jsr(m, 0x30b6, 0, (uint8_t)(param & 7), 0); break;   /* noise shot by weapon type */
    case SC_HIT: call_jsr(m, 0x30d5, 0, (uint8_t)(param & 7), 0); break;    /* hit / explosion noise */
    case SC_RESCUE: /* the C64 rescue sweep: voice 3 saw falling from $96 */
        if (m->ram[0x5c]) break;
        m->cpu.wr(m, 0xd413, 0x0f); m->cpu.wr(m, 0xd414, 0xf0);
        m->ram[0x5d] = 0x96; m->ram[0x5c] = 1; break;
    case SC_TELEPORT: /* rising triangle sweep from $14 */
        if (m->ram[0x5c]) break;
        m->cpu.wr(m, 0xd413, 0x0f); m->cpu.wr(m, 0xd414, 0xf0);
        m->cpu.wr(m, 0xd40f, 0x14); m->cpu.wr(m, 0xd412, 0x11);
        m->ram[0x5d] = 0x14; m->ram[0x5c] = 2; break;
    case SC_SELECT: /* short rising sweep from $0a */
        if (m->ram[0x5c]) break;
        m->cpu.wr(m, 0xd413, 0x0f); m->cpu.wr(m, 0xd414, 0xf0);
        m->ram[0x5d] = 0x0a; m->ram[0x5c] = 3; break;
    }
}

/* one 50 Hz tick of the C64 sound code: the music part of the raster interrupt (which ends in the
   voice-3 sweep handler) plus the sweep handler for the two other raster splits */
static void tick(sidecar *s) {
    c64 *m = s->m;
    if (s->music_on) call_irq(m, 0x19a7, 0);
    else call_irq(m, 0x1948, 0);
    call_irq(m, 0x1948, 0);
    call_irq(m, 0x1948, 0);
    sid_clock(&m->sid, 19656);
    int n = m->sid.out_len;
    if (s->fifo_n + n > (int)(sizeof s->fifo / sizeof s->fifo[0])) n = (int)(sizeof s->fifo / sizeof s->fifo[0]) - s->fifo_n;
    memcpy(s->fifo + s->fifo_n, m->sid.out, (size_t)n * sizeof(float));
    s->fifo_n += n;
    m->sid.out_len = 0;
}

void sidecar_render(sidecar *s, float *out, int n) {
    if (!s->ok) { memset(out, 0, (size_t)n * sizeof(float)); return; }
    while (s->fifo_n < n) tick(s);
    memcpy(out, s->fifo, (size_t)n * sizeof(float));
    memmove(s->fifo, s->fifo + n, (size_t)(s->fifo_n - n) * sizeof(float));
    s->fifo_n -= n;
}

size_t sidecar_state_size(void) { return sizeof(c64); }
