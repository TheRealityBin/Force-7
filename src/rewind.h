#ifndef REWIND_H
#define REWIND_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    size_t state_size;
    uint8_t *cur, *tmp, *ring;
    size_t cap, used;
    size_t *ent_off, *ent_len; size_t max_entries, head, n;
    int have_cur;
} rewind_buf;

void rewind_init(rewind_buf *r, size_t state_size, size_t budget_bytes);
void rewind_free(rewind_buf *r);
void rewind_reset(rewind_buf *r);
void rewind_push(rewind_buf *r, const uint8_t *state);   /* call once per frame */
int rewind_pop(rewind_buf *r, uint8_t *state_out);       /* previous frame's state, 0 if none */

size_t rle_xor_encode(const uint8_t *a, const uint8_t *ref, size_t n, uint8_t *out); /* ref may be NULL */
void rle_xor_decode(const uint8_t *in, size_t in_len, uint8_t *dst, size_t n);
size_t rle_bound(size_t n);
#endif
