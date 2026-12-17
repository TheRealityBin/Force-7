#include "cpu6502.h"

#define RD(a) c->rd(c->ctx, (uint16_t)(a))
#define WR(a, v) c->wr(c->ctx, (uint16_t)(a), (uint8_t)(v))
#define PUSH(v) WR(0x100 | c->s--, (v))
#define POP() RD(0x100 | ++c->s)
#define SETNZ(v) (c->p = (uint8_t)((c->p & ~(FN | FZ)) | ((v) & 0x80) | (((v) & 0xff) ? 0 : FZ)))

static uint16_t rd16(cpu6502 *c, uint16_t a) { return (uint16_t)(RD(a) | (RD((uint16_t)(a + 1)) << 8)); }
static uint16_t rd16zp(cpu6502 *c, uint8_t a) { return (uint16_t)(RD(a) | (RD((uint8_t)(a + 1)) << 8)); }

void cpu_reset(cpu6502 *c) {
    c->a = c->x = c->y = 0;
    c->s = 0xfd;
    c->p = FU | FI;
    c->jammed = 0;
    c->pc = rd16(c, 0xfffc);
}

static void interrupt(cpu6502 *c, uint16_t vec, int brk) {
    PUSH(c->pc >> 8);
    PUSH(c->pc & 0xff);
    PUSH((c->p | FU | (brk ? FB : 0)) & (brk ? 0xff : ~FB));
    c->p |= FI;
    c->pc = rd16(c, vec);
}

static void adc(cpu6502 *c, uint8_t v) {
    if (c->p & FD) {
        unsigned lo = (c->a & 0x0f) + (v & 0x0f) + (c->p & FC);
        unsigned hi = (c->a & 0xf0) + (v & 0xf0);
        uint8_t bin = (uint8_t)(c->a + v + (c->p & FC));
        c->p &= ~(FN | FV | FZ | FC);
        if (!bin) c->p |= FZ;
        if (lo > 9) { hi += 0x10; lo += 6; }
        if (hi & 0x80) c->p |= FN;
        if (~(c->a ^ v) & (c->a ^ hi) & 0x80) c->p |= FV;
        if (hi > 0x90) hi += 0x60;
        if (hi > 0xff) c->p |= FC;
        c->a = (uint8_t)((lo & 0x0f) | (hi & 0xf0));
    } else {
        unsigned r = c->a + v + (c->p & FC);
        c->p &= ~(FV | FC);
        if (~(c->a ^ v) & (c->a ^ r) & 0x80) c->p |= FV;
        if (r > 0xff) c->p |= FC;
        c->a = (uint8_t)r;
        SETNZ(c->a);
    }
}

static void sbc(cpu6502 *c, uint8_t v) {
    unsigned r = c->a - v - (~c->p & FC ? 1 : 0);
    if (c->p & FD) {
        unsigned lo = (c->a & 0x0f) - (v & 0x0f) - ((c->p & FC) ? 0 : 1);
        unsigned hi = (c->a & 0xf0) - (v & 0xf0);
        if (lo & 0x10) { lo -= 6; hi -= 0x10; }
        if (hi & 0x100) hi -= 0x60;
        c->p &= ~(FN | FV | FZ | FC);
        if (r < 0x100) c->p |= FC;
        if (!(r & 0xff)) c->p |= FZ;
        if (r & 0x80) c->p |= FN;
        if ((c->a ^ v) & (c->a ^ r) & 0x80) c->p |= FV;
        c->a = (uint8_t)((lo & 0x0f) | (hi & 0xf0));
    } else {
        c->p &= ~(FV | FC);
        if ((c->a ^ v) & (c->a ^ r) & 0x80) c->p |= FV;
        if (r < 0x100) c->p |= FC;
        c->a = (uint8_t)r;
        SETNZ(c->a);
    }
}

static void cmp(cpu6502 *c, uint8_t r, uint8_t v) {
    unsigned t = r - v;
    c->p = (uint8_t)((c->p & ~FC) | (r >= v ? FC : 0));
    SETNZ(t & 0xff);
}

static uint8_t asl(cpu6502 *c, uint8_t v) { c->p = (uint8_t)((c->p & ~FC) | (v >> 7)); v <<= 1; SETNZ(v); return v; }
static uint8_t lsr(cpu6502 *c, uint8_t v) { c->p = (uint8_t)((c->p & ~FC) | (v & 1)); v >>= 1; SETNZ(v); return v; }
static uint8_t rol(cpu6502 *c, uint8_t v) { uint8_t o = c->p & FC; c->p = (uint8_t)((c->p & ~FC) | (v >> 7)); v = (uint8_t)((v << 1) | o); SETNZ(v); return v; }
static uint8_t ror(cpu6502 *c, uint8_t v) { uint8_t o = (uint8_t)((c->p & FC) << 7); c->p = (uint8_t)((c->p & ~FC) | (v & 1)); v = (uint8_t)((v >> 1) | o); SETNZ(v); return v; }

int cpu_step(cpu6502 *c) {
    if (c->jammed) { c->cycles += 2; return 2; }
    if (c->nmi_edge) {
        c->nmi_edge = 0;
        interrupt(c, 0xfffa, 0);
        c->cycles += 7;
        return 7;
    }
    if (c->irq_line && !(c->p & FI)) {
        interrupt(c, 0xfffe, 0);
        c->cycles += 7;
        return 7;
    }
    uint8_t op = RD(c->pc++);
    int cyc = 0;
    uint16_t ea = 0;
    uint8_t v, t;
    int pg = 0; /* page crossed */

/* addressing modes */
#define IMM() (ea = c->pc++)
#define ZP() (ea = RD(c->pc++))
#define ZPX() (ea = (uint8_t)(RD(c->pc++) + c->x))
#define ZPY() (ea = (uint8_t)(RD(c->pc++) + c->y))
#define ABS() (ea = rd16(c, c->pc), c->pc += 2)
#define ABX() do { uint16_t b = rd16(c, c->pc); c->pc += 2; ea = (uint16_t)(b + c->x); pg = (b ^ ea) > 0xff; } while (0)
#define ABY() do { uint16_t b = rd16(c, c->pc); c->pc += 2; ea = (uint16_t)(b + c->y); pg = (b ^ ea) > 0xff; } while (0)
#define IZX() (ea = rd16zp(c, (uint8_t)(RD(c->pc++) + c->x)))
#define IZY() do { uint16_t b = rd16zp(c, RD(c->pc++)); ea = (uint16_t)(b + c->y); pg = (b ^ ea) > 0xff; } while (0)
#define BR(cond) do { int8_t o = (int8_t)RD(c->pc++); cyc = 2; if (cond) { uint16_t n = (uint16_t)(c->pc + o); cyc += 1 + ((n ^ c->pc) > 0xff); c->pc = n; } } while (0)

    switch (op) {
    /* LDA */
    case 0xa9: IMM(); c->a = RD(ea); SETNZ(c->a); cyc = 2; break;
    case 0xa5: ZP(); c->a = RD(ea); SETNZ(c->a); cyc = 3; break;
    case 0xb5: ZPX(); c->a = RD(ea); SETNZ(c->a); cyc = 4; break;
    case 0xad: ABS(); c->a = RD(ea); SETNZ(c->a); cyc = 4; break;
    case 0xbd: ABX(); c->a = RD(ea); SETNZ(c->a); cyc = 4 + pg; break;
    case 0xb9: ABY(); c->a = RD(ea); SETNZ(c->a); cyc = 4 + pg; break;
    case 0xa1: IZX(); c->a = RD(ea); SETNZ(c->a); cyc = 6; break;
    case 0xb1: IZY(); c->a = RD(ea); SETNZ(c->a); cyc = 5 + pg; break;
    /* LDX */
    case 0xa2: IMM(); c->x = RD(ea); SETNZ(c->x); cyc = 2; break;
    case 0xa6: ZP(); c->x = RD(ea); SETNZ(c->x); cyc = 3; break;
    case 0xb6: ZPY(); c->x = RD(ea); SETNZ(c->x); cyc = 4; break;
    case 0xae: ABS(); c->x = RD(ea); SETNZ(c->x); cyc = 4; break;
    case 0xbe: ABY(); c->x = RD(ea); SETNZ(c->x); cyc = 4 + pg; break;
    /* LDY */
    case 0xa0: IMM(); c->y = RD(ea); SETNZ(c->y); cyc = 2; break;
    case 0xa4: ZP(); c->y = RD(ea); SETNZ(c->y); cyc = 3; break;
    case 0xb4: ZPX(); c->y = RD(ea); SETNZ(c->y); cyc = 4; break;
    case 0xac: ABS(); c->y = RD(ea); SETNZ(c->y); cyc = 4; break;
    case 0xbc: ABX(); c->y = RD(ea); SETNZ(c->y); cyc = 4 + pg; break;
    /* STA */
    case 0x85: ZP(); WR(ea, c->a); cyc = 3; break;
    case 0x95: ZPX(); WR(ea, c->a); cyc = 4; break;
    case 0x8d: ABS(); WR(ea, c->a); cyc = 4; break;
    case 0x9d: ABX(); WR(ea, c->a); cyc = 5; break;
    case 0x99: ABY(); WR(ea, c->a); cyc = 5; break;
    case 0x81: IZX(); WR(ea, c->a); cyc = 6; break;
    case 0x91: IZY(); WR(ea, c->a); cyc = 6; break;
    /* STX/STY */
    case 0x86: ZP(); WR(ea, c->x); cyc = 3; break;
    case 0x96: ZPY(); WR(ea, c->x); cyc = 4; break;
    case 0x8e: ABS(); WR(ea, c->x); cyc = 4; break;
    case 0x84: ZP(); WR(ea, c->y); cyc = 3; break;
    case 0x94: ZPX(); WR(ea, c->y); cyc = 4; break;
    case 0x8c: ABS(); WR(ea, c->y); cyc = 4; break;
    /* transfers */
    case 0xaa: c->x = c->a; SETNZ(c->x); cyc = 2; break;
    case 0xa8: c->y = c->a; SETNZ(c->y); cyc = 2; break;
    case 0x8a: c->a = c->x; SETNZ(c->a); cyc = 2; break;
    case 0x98: c->a = c->y; SETNZ(c->a); cyc = 2; break;
    case 0xba: c->x = c->s; SETNZ(c->x); cyc = 2; break;
    case 0x9a: c->s = c->x; cyc = 2; break;
    /* stack */
    case 0x48: PUSH(c->a); cyc = 3; break;
    case 0x08: PUSH(c->p | FB | FU); cyc = 3; break;
    case 0x68: c->a = POP(); SETNZ(c->a); cyc = 4; break;
    case 0x28: c->p = (uint8_t)((POP() & ~FB) | FU); cyc = 4; break;
    /* logic */
#define LOGIC(base, OPX) \
    case base + 0x09: IMM(); c->a OPX RD(ea); SETNZ(c->a); cyc = 2; break; \
    case base + 0x05: ZP(); c->a OPX RD(ea); SETNZ(c->a); cyc = 3; break; \
    case base + 0x15: ZPX(); c->a OPX RD(ea); SETNZ(c->a); cyc = 4; break; \
    case base + 0x0d: ABS(); c->a OPX RD(ea); SETNZ(c->a); cyc = 4; break; \
    case base + 0x1d: ABX(); c->a OPX RD(ea); SETNZ(c->a); cyc = 4 + pg; break; \
    case base + 0x19: ABY(); c->a OPX RD(ea); SETNZ(c->a); cyc = 4 + pg; break; \
    case base + 0x01: IZX(); c->a OPX RD(ea); SETNZ(c->a); cyc = 6; break; \
    case base + 0x11: IZY(); c->a OPX RD(ea); SETNZ(c->a); cyc = 5 + pg; break;
    LOGIC(0x00, |=)
    LOGIC(0x20, &=)
    LOGIC(0x40, ^=)
#define ARITH(base, FN_) \
    case base + 0x09: IMM(); FN_(c, RD(ea)); cyc = 2; break; \
    case base + 0x05: ZP(); FN_(c, RD(ea)); cyc = 3; break; \
    case base + 0x15: ZPX(); FN_(c, RD(ea)); cyc = 4; break; \
    case base + 0x0d: ABS(); FN_(c, RD(ea)); cyc = 4; break; \
    case base + 0x1d: ABX(); FN_(c, RD(ea)); cyc = 4 + pg; break; \
    case base + 0x19: ABY(); FN_(c, RD(ea)); cyc = 4 + pg; break; \
    case base + 0x01: IZX(); FN_(c, RD(ea)); cyc = 6; break; \
    case base + 0x11: IZY(); FN_(c, RD(ea)); cyc = 5 + pg; break;
    ARITH(0x60, adc)
    ARITH(0xe0, sbc)
    case 0xeb: IMM(); sbc(c, RD(ea)); cyc = 2; break; /* undoc SBC */
    /* CMP */
    case 0xc9: IMM(); cmp(c, c->a, RD(ea)); cyc = 2; break;
    case 0xc5: ZP(); cmp(c, c->a, RD(ea)); cyc = 3; break;
    case 0xd5: ZPX(); cmp(c, c->a, RD(ea)); cyc = 4; break;
    case 0xcd: ABS(); cmp(c, c->a, RD(ea)); cyc = 4; break;
    case 0xdd: ABX(); cmp(c, c->a, RD(ea)); cyc = 4 + pg; break;
    case 0xd9: ABY(); cmp(c, c->a, RD(ea)); cyc = 4 + pg; break;
    case 0xc1: IZX(); cmp(c, c->a, RD(ea)); cyc = 6; break;
    case 0xd1: IZY(); cmp(c, c->a, RD(ea)); cyc = 5 + pg; break;
    case 0xe0: IMM(); cmp(c, c->x, RD(ea)); cyc = 2; break;
    case 0xe4: ZP(); cmp(c, c->x, RD(ea)); cyc = 3; break;
    case 0xec: ABS(); cmp(c, c->x, RD(ea)); cyc = 4; break;
    case 0xc0: IMM(); cmp(c, c->y, RD(ea)); cyc = 2; break;
    case 0xc4: ZP(); cmp(c, c->y, RD(ea)); cyc = 3; break;
    case 0xcc: ABS(); cmp(c, c->y, RD(ea)); cyc = 4; break;
    /* BIT */
    case 0x24: ZP(); v = RD(ea); c->p = (uint8_t)((c->p & ~(FN | FV | FZ)) | (v & 0xc0) | ((c->a & v) ? 0 : FZ)); cyc = 3; break;
    case 0x2c: ABS(); v = RD(ea); c->p = (uint8_t)((c->p & ~(FN | FV | FZ)) | (v & 0xc0) | ((c->a & v) ? 0 : FZ)); cyc = 4; break;
    /* INC/DEC mem: RMW does a dummy write of the old value (matters for I/O regs) */
#define RMW(opc, mode, cy, F) case opc: mode(); v = RD(ea); WR(ea, v); v = F; WR(ea, v); cyc = cy; break;
#define INCV (uint8_t)(v + 1), SETNZ(v), v
    case 0xe6: ZP(); v = RD(ea); WR(ea, v); v++; SETNZ(v); WR(ea, v); cyc = 5; break;
    case 0xf6: ZPX(); v = RD(ea); WR(ea, v); v++; SETNZ(v); WR(ea, v); cyc = 6; break;
    case 0xee: ABS(); v = RD(ea); WR(ea, v); v++; SETNZ(v); WR(ea, v); cyc = 6; break;
    case 0xfe: ABX(); v = RD(ea); WR(ea, v); v++; SETNZ(v); WR(ea, v); cyc = 7; break;
    case 0xc6: ZP(); v = RD(ea); WR(ea, v); v--; SETNZ(v); WR(ea, v); cyc = 5; break;
    case 0xd6: ZPX(); v = RD(ea); WR(ea, v); v--; SETNZ(v); WR(ea, v); cyc = 6; break;
    case 0xce: ABS(); v = RD(ea); WR(ea, v); v--; SETNZ(v); WR(ea, v); cyc = 6; break;
    case 0xde: ABX(); v = RD(ea); WR(ea, v); v--; SETNZ(v); WR(ea, v); cyc = 7; break;
    case 0xe8: c->x++; SETNZ(c->x); cyc = 2; break;
    case 0xc8: c->y++; SETNZ(c->y); cyc = 2; break;
    case 0xca: c->x--; SETNZ(c->x); cyc = 2; break;
    case 0x88: c->y--; SETNZ(c->y); cyc = 2; break;
    /* shifts */
    case 0x0a: c->a = asl(c, c->a); cyc = 2; break;
    case 0x4a: c->a = lsr(c, c->a); cyc = 2; break;
    case 0x2a: c->a = rol(c, c->a); cyc = 2; break;
    case 0x6a: c->a = ror(c, c->a); cyc = 2; break;
#define SHIFT(o, F) \
    case o + 0x06: ZP(); v = RD(ea); WR(ea, v); WR(ea, F(c, v)); cyc = 5; break; \
    case o + 0x16: ZPX(); v = RD(ea); WR(ea, v); WR(ea, F(c, v)); cyc = 6; break; \
    case o + 0x0e: ABS(); v = RD(ea); WR(ea, v); WR(ea, F(c, v)); cyc = 6; break; \
    case o + 0x1e: ABX(); v = RD(ea); WR(ea, v); WR(ea, F(c, v)); cyc = 7; break;
    SHIFT(0x00, asl)
    SHIFT(0x40, lsr)
    SHIFT(0x20, rol)
    SHIFT(0x60, ror)
    /* jumps */
    case 0x4c: c->pc = rd16(c, c->pc); cyc = 3; break;
    case 0x6c: { uint16_t p = rd16(c, c->pc); c->pc = (uint16_t)(RD(p) | (RD((p & 0xff00) | ((p + 1) & 0xff)) << 8)); cyc = 5; } break;
    case 0x20: { uint16_t d = rd16(c, c->pc); c->pc++; PUSH(c->pc >> 8); PUSH(c->pc & 0xff); c->pc = d; cyc = 6; } break;
    case 0x60: { uint16_t l = POP(); uint16_t h = POP(); c->pc = (uint16_t)(((h << 8) | l) + 1); cyc = 6; } break;
    case 0x40: { c->p = (uint8_t)((POP() & ~FB) | FU); uint16_t l = POP(); uint16_t h = POP(); c->pc = (uint16_t)((h << 8) | l); cyc = 6; } break;
    case 0x00: c->pc++; interrupt(c, 0xfffe, 1); cyc = 7; break;
    /* branches */
    case 0x10: BR(!(c->p & FN)); break;
    case 0x30: BR(c->p & FN); break;
    case 0x50: BR(!(c->p & FV)); break;
    case 0x70: BR(c->p & FV); break;
    case 0x90: BR(!(c->p & FC)); break;
    case 0xb0: BR(c->p & FC); break;
    case 0xd0: BR(!(c->p & FZ)); break;
    case 0xf0: BR(c->p & FZ); break;
    /* flags */
    case 0x18: c->p &= ~FC; cyc = 2; break;
    case 0x38: c->p |= FC; cyc = 2; break;
    case 0x58: c->p &= ~FI; cyc = 2; break;
    case 0x78: c->p |= FI; cyc = 2; break;
    case 0xb8: c->p &= ~FV; cyc = 2; break;
    case 0xd8: c->p &= ~FD; cyc = 2; break;
    case 0xf8: c->p |= FD; cyc = 2; break;
    case 0xea: cyc = 2; break;
    /* undocumented NOPs */
    case 0x1a: case 0x3a: case 0x5a: case 0x7a: case 0xda: case 0xfa: cyc = 2; break;
    case 0x80: case 0x82: case 0x89: case 0xc2: case 0xe2: c->pc++; cyc = 2; break;
    case 0x04: case 0x44: case 0x64: ZP(); RD(ea); cyc = 3; break;
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xd4: case 0xf4: ZPX(); RD(ea); cyc = 4; break;
    case 0x0c: ABS(); RD(ea); cyc = 4; break;
    case 0x1c: case 0x3c: case 0x5c: case 0x7c: case 0xdc: case 0xfc: ABX(); RD(ea); cyc = 4 + pg; break;
    /* LAX */
    case 0xa7: ZP(); c->a = c->x = RD(ea); SETNZ(c->a); cyc = 3; break;
    case 0xb7: ZPY(); c->a = c->x = RD(ea); SETNZ(c->a); cyc = 4; break;
    case 0xaf: ABS(); c->a = c->x = RD(ea); SETNZ(c->a); cyc = 4; break;
    case 0xbf: ABY(); c->a = c->x = RD(ea); SETNZ(c->a); cyc = 4 + pg; break;
    case 0xa3: IZX(); c->a = c->x = RD(ea); SETNZ(c->a); cyc = 6; break;
    case 0xb3: IZY(); c->a = c->x = RD(ea); SETNZ(c->a); cyc = 5 + pg; break;
    case 0xab: IMM(); c->a = c->x = (uint8_t)((c->a | 0xee) & RD(ea)); SETNZ(c->a); cyc = 2; break;
    /* SAX */
    case 0x87: ZP(); WR(ea, c->a & c->x); cyc = 3; break;
    case 0x97: ZPY(); WR(ea, c->a & c->x); cyc = 4; break;
    case 0x8f: ABS(); WR(ea, c->a & c->x); cyc = 4; break;
    case 0x83: IZX(); WR(ea, c->a & c->x); cyc = 6; break;
    /* combined RMW illegals */
#define ILL(o, body) \
    case o + 0x07: ZP(); v = RD(ea); WR(ea, v); body; cyc = 5; break; \
    case o + 0x17: ZPX(); v = RD(ea); WR(ea, v); body; cyc = 6; break; \
    case o + 0x0f: ABS(); v = RD(ea); WR(ea, v); body; cyc = 6; break; \
    case o + 0x1f: ABX(); v = RD(ea); WR(ea, v); body; cyc = 7; break; \
    case o + 0x1b: ABY(); v = RD(ea); WR(ea, v); body; cyc = 7; break; \
    case o + 0x03: IZX(); v = RD(ea); WR(ea, v); body; cyc = 8; break; \
    case o + 0x13: IZY(); v = RD(ea); WR(ea, v); body; cyc = 8; break;
    ILL(0x00, (t = asl(c, v), WR(ea, t), c->a |= t, SETNZ(c->a)))           /* SLO */
    ILL(0x20, (t = rol(c, v), WR(ea, t), c->a &= t, SETNZ(c->a)))           /* RLA */
    ILL(0x40, (t = lsr(c, v), WR(ea, t), c->a ^= t, SETNZ(c->a)))           /* SRE */
    ILL(0x60, (t = ror(c, v), WR(ea, t), adc(c, t)))                        /* RRA */
    ILL(0xc0, (t = (uint8_t)(v - 1), WR(ea, t), cmp(c, c->a, t)))           /* DCP */
    ILL(0xe0, (t = (uint8_t)(v + 1), WR(ea, t), sbc(c, t)))                 /* ISC */
    case 0x0b: case 0x2b: IMM(); c->a &= RD(ea); SETNZ(c->a); c->p = (uint8_t)((c->p & ~FC) | (c->a >> 7)); cyc = 2; break; /* ANC */
    case 0x4b: IMM(); c->a &= RD(ea); c->a = lsr(c, c->a); cyc = 2; break; /* ALR */
    case 0x6b: IMM(); c->a &= RD(ea); c->a = (uint8_t)((c->a >> 1) | ((c->p & FC) << 7)); SETNZ(c->a);
        c->p = (uint8_t)((c->p & ~(FC | FV)) | ((c->a >> 6) & 1) | (((c->a >> 6) ^ (c->a >> 5)) & 1 ? FV : 0)); cyc = 2; break; /* ARR (binary) */
    case 0xcb: IMM(); { unsigned r = (unsigned)(c->a & c->x) - RD(ea); c->p = (uint8_t)((c->p & ~FC) | (r < 0x100 ? FC : 0)); c->x = (uint8_t)r; SETNZ(c->x); } cyc = 2; break; /* SBX */
    case 0xbb: ABY(); c->a = c->x = c->s = (uint8_t)(RD(ea) & c->s); SETNZ(c->a); cyc = 4 + pg; break; /* LAS */
    case 0x9c: ABX(); WR(ea, c->y & ((ea >> 8) + 1)); cyc = 5; break; /* SHY */
    case 0x9e: ABY(); WR(ea, c->x & ((ea >> 8) + 1)); cyc = 5; break; /* SHX */
    case 0x9f: ABY(); WR(ea, c->a & c->x & ((ea >> 8) + 1)); cyc = 5; break; /* SHA */
    case 0x93: IZY(); WR(ea, c->a & c->x & ((ea >> 8) + 1)); cyc = 6; break;
    case 0x9b: ABY(); c->s = c->a & c->x; WR(ea, c->s & ((ea >> 8) + 1)); cyc = 5; break; /* TAS */
    case 0x8b: IMM(); c->a = (uint8_t)((c->a | 0xee) & c->x & RD(ea)); SETNZ(c->a); cyc = 2; break; /* XAA */
    default: /* KIL/JAM */
        c->jammed = 1; c->pc--; cyc = 2; break;
    }
    c->cycles += (unsigned)cyc;
    return cyc;
}
