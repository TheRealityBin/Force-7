/* SID sidecar: a sound-only C64 running the C64 version's own music player and effect routines,
 * so the Apple II version can be heard with the C64 soundtrack and effects. */
#ifndef SIDECAR_H
#define SIDECAR_H
#include <stdint.h>
#include <stddef.h>
#include "c64.h"

enum { SC_SHOT, SC_HIT, SC_RESCUE, SC_TELEPORT, SC_SELECT };

typedef struct {
    c64 *m;
    int ok;
    float fifo[16384]; int fifo_n;
    int music_on;
} sidecar;

/* boots the C64 game image (to its entry point plus a moment for init); returns 0 on success */
int sidecar_init(sidecar *s, const uint8_t *prg, size_t len, uint16_t sys, uint16_t skip_from, uint16_t skip_to,
                 uint16_t skip2_from, uint16_t skip2_to, uint16_t entry, int sid8580);
void sidecar_free(sidecar *s);
void sidecar_event(sidecar *s, int kind, int param);
/* produce n output samples (runs 50 Hz sound ticks as needed) */
void sidecar_render(sidecar *s, float *out, int n);
size_t sidecar_state_size(void);
#endif
