/* Media extraction: finds Force 7 in the user's own C64 (T64/D64/PRG) and Apple II (DSK/DO/2MG-style) images. */
#ifndef MEDIA_H
#define MEDIA_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    char name[17];
    uint16_t load;
    uint8_t *data; int len;   /* payload without load address */
} c64_file;

typedef struct {
    c64_file files[64]; int n;
} c64_media;

int media_c64_open(const uint8_t *img, size_t len, const char *ext, c64_media *out);
int media_c64_pick_game(const c64_media *m);     /* index of main Force 7 program, -1 if none */
int media_c64_sys_addr(const c64_file *f);        /* parse "SYS nnnn" BASIC stub, -1 if none */
void media_c64_free(c64_media *m);

/* Apple II: normalises any 140K image to a 143360-byte DOS-order image. */
int media_a2_normalise(const uint8_t *img, size_t len, const char *ext, uint8_t *out143360);
/* identification by sector content: 1 = cracked (bootable), 2 = original dump with protected tracks missing, 0 unknown */
int media_a2_identify(const uint8_t *dsk);

uint32_t crc32_buf(const uint8_t *p, size_t n);
#endif
