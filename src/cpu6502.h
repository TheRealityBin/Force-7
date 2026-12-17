/* NMOS 6502 core (documented + stable undocumented opcodes).
 * Instruction-granular, exact base cycle counts incl. page-cross and branch penalties.
 * Bus access goes through callbacks so the same core drives the C64 and Apple IIe machines. */
#ifndef CPU6502_H
#define CPU6502_H
#include <stdint.h>

typedef uint8_t (*cpu_read_fn)(void *ctx, uint16_t addr);
typedef void (*cpu_write_fn)(void *ctx, uint16_t addr, uint8_t v);

typedef struct {
    uint16_t pc;
    uint8_t a, x, y, s, p;
    uint8_t irq_line;   /* level-triggered, OR of sources */
    uint8_t nmi_edge;   /* set by machine on NMI falling edge */
    uint8_t jammed;
    uint64_t cycles;
    void *ctx;
    cpu_read_fn rd;
    cpu_write_fn wr;
} cpu6502;

enum { FC = 1, FZ = 2, FI = 4, FD = 8, FB = 16, FU = 32, FV = 64, FN = 128 };

void cpu_reset(cpu6502 *c);
int cpu_step(cpu6502 *c);             /* executes one instruction (or interrupt), returns cycles */
#endif
