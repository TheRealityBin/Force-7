/* Commodore 64 runtime for the Force 7 recomp.
 * No Commodore ROMs are used: the KERNAL entry points the game calls are implemented natively (HLE). */
#ifndef C64_H
#define C64_H
#include <stdint.h>
#include <stddef.h>
#include "cpu6502.h"
#include "sid.h"

#define C64_FB_W 384
#define C64_FB_H 272

typedef struct {
    uint8_t pra, prb, ddra, ddrb;
    uint16_t ta, tb, ta_latch, tb_latch;
    uint8_t cra, crb, icr_mask, icr_data;
    uint8_t tod[4], tod_alarm[4], tod_latch[4], tod_latched, tod_stopped;
    uint32_t tod_div;
} c64_cia;

typedef void (*sid_hook_fn)(void *user, int reg, uint8_t v, uint16_t pc, uint64_t cycle);

typedef struct c64 {
    cpu6502 cpu;
    /* version patches: when PC reaches bp_from[i], continue at bp_to[i] (crack-intro skips etc.) */
    uint16_t bp_from[8], bp_to[8]; int n_bp;
    uint16_t watch_pc; int watch_hit;      /* set when PC == watch_pc (game entry detection) */
    /* execution hooks (sound-event mapping): hook_fn(user, idx) when PC == hook_pc[idx] */
    uint16_t hook_pc[32]; int n_hook;
    void (*hook_fn)(void *user, int idx); void *hook_user;
    void (*trace_fn)(void *user, uint16_t pc); /* debug: every instruction */
    uint8_t ram[65536];
    uint8_t color[1024];
    uint8_t port, ddr;
    /* VIC-II */
    uint8_t vic[64];
    uint16_t raster, raster_cmp;
    int line_cycle;
    uint8_t irq_flags;          /* $d019 low bits */
    uint8_t rc, display_state, den_latch;
    uint16_t vc_base, vc;
    uint8_t sprite_row[8];      /* per-sprite current row (mc base) */
    uint8_t sprite_active[8];
    int lines, cycles_per_line;
    int stall;                  /* cycles CPU is held by VIC DMA */
    uint8_t cdat[40], ccol[40], vborder, nmi_prev;
    c64_cia cia1, cia2;
    sid_chip sid;
    /* input */
    uint8_t keymatrix[8];       /* bit set = key down; [col] -> rows bits  */
    uint8_t joy2, joy1;         /* bit0 up,1 down,2 left,3 right,4 fire (1=pressed) */
    uint8_t restore_pressed;
    /* kernal HLE state */
    uint8_t last_scan_code;
    uint16_t unknown_rom_calls[64]; int n_unknown;
    uint64_t frame;
    int ntsc;
    int trace_pages;
    /* hooks (not saved) */
    sid_hook_fn sid_hook; void *sid_hook_user;
    void (*log)(const char *msg);
    uint8_t charrom[4096];      /* replacement character set (original art) */
    uint32_t fb[C64_FB_W * C64_FB_H]; /* must stay last: not part of save states */
} c64;

void c64_init(c64 *m, int ntsc, double audio_rate);
int c64_load_prg(c64 *m, const uint8_t *data, int len, int has_load_addr, uint16_t addr);
void c64_start_basic_sys(c64 *m, uint16_t addr, uint16_t prog_end);
void c64_run_frame(c64 *m);
void c64_key(c64 *m, int matrix_code, int down);  /* matrix_code = col*8+row */
size_t c64_state_size(void);   /* bytes of state (excludes framebuffer) */
void c64_save_state(const c64 *m, uint8_t *buf);
void c64_load_state(c64 *m, const uint8_t *buf);

/* C64 matrix codes (col*8+row) used by the front end */
enum {
    CK_DEL = 0x00, CK_RETURN = 0x01, CK_CRSR_LR = 0x02, CK_F7 = 0x03, CK_F1 = 0x04, CK_F3 = 0x05, CK_F5 = 0x06, CK_CRSR_UD = 0x07,
    CK_3 = 0x08, CK_W = 0x09, CK_A = 0x0a, CK_4 = 0x0b, CK_Z = 0x0c, CK_S = 0x0d, CK_E = 0x0e, CK_LSHIFT = 0x0f,
    CK_5 = 0x10, CK_R = 0x11, CK_D = 0x12, CK_6 = 0x13, CK_C = 0x14, CK_F = 0x15, CK_T = 0x16, CK_X = 0x17,
    CK_7 = 0x18, CK_Y = 0x19, CK_G = 0x1a, CK_8 = 0x1b, CK_B = 0x1c, CK_H = 0x1d, CK_U = 0x1e, CK_V = 0x1f,
    CK_9 = 0x20, CK_I = 0x21, CK_J = 0x22, CK_0 = 0x23, CK_M = 0x24, CK_K = 0x25, CK_O = 0x26, CK_N = 0x27,
    CK_PLUS = 0x28, CK_P = 0x29, CK_L = 0x2a, CK_MINUS = 0x2b, CK_PERIOD = 0x2c, CK_COLON = 0x2d, CK_AT = 0x2e, CK_COMMA = 0x2f,
    CK_POUND = 0x30, CK_ASTER = 0x31, CK_SEMI = 0x32, CK_HOME = 0x33, CK_RSHIFT = 0x34, CK_EQUAL = 0x35, CK_UPARROW = 0x36, CK_SLASH = 0x37,
    CK_1 = 0x38, CK_LEFTARROW = 0x39, CK_CTRL = 0x3a, CK_2 = 0x3b, CK_SPACE = 0x3c, CK_CBM = 0x3d, CK_Q = 0x3e, CK_RUNSTOP = 0x3f
};
#endif
