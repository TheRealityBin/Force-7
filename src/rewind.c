#include "rewind.h"
#include <stdlib.h>
#include <string.h>

/* XOR-delta + zero-run RLE.  Format: repeat { varint zero_run, varint lit_len, lit bytes } */
static size_t put_varint(uint8_t *o, size_t v) { size_t n = 0; do { uint8_t b = v & 127; v >>= 7; o[n++] = (uint8_t)(b | (v ? 128 : 0)); } while (v); return n; }
static size_t get_varint(const uint8_t *p, size_t *v) { size_t n = 0, s = 0; *v = 0; uint8_t b; do { b = p[n++]; *v |= (size_t)(b & 127) << s; s += 7; } while (b & 128); return n; }

size_t rle_xor_encode(const uint8_t *a, const uint8_t *b, size_t n, uint8_t *out) {
    size_t i = 0, o = 0;
    while (i < n) {
        size_t z = i;
        while (z < n && a[z] == (b ? b[z] : 0)) z++;
        size_t zr = z - i;
        size_t l = z;
        /* literal run until 8 consecutive equal bytes */
        size_t eq = 0;
        while (l < n) {
            if (a[l] == (b ? b[l] : 0)) { if (++eq >= 8) { l -= 7; break; } } else eq = 0;
            l++;
        }
        if (l > n) l = n;
        size_t ll = l - z;
        o += put_varint(out + o, zr);
        o += put_varint(out + o, ll);
        for (size_t k = 0; k < ll; k++) out[o++] = (uint8_t)(a[z + k] ^ (b ? b[z + k] : 0));
        i = l;
    }
    return o;
}

void rle_xor_decode(const uint8_t *in, size_t in_len, uint8_t *dst, size_t n) {
    /* dst ^= delta (dst holds the reference; for absolute data pass a zeroed dst) */
    size_t p = 0, i = 0;
    while (p < in_len && i <= n) {
        size_t zr, ll;
        p += get_varint(in + p, &zr);
        p += get_varint(in + p, &ll);
        i += zr;
        for (size_t k = 0; k < ll && i < n; k++) dst[i++] ^= in[p++];
    }
}

size_t rle_bound(size_t n) { return n + n / 4 + 64; }

void rewind_init(rewind_buf *r, size_t state_size, size_t budget_bytes) {
    rewind_free(r);
    r->state_size = state_size;
    r->cur = (uint8_t *)calloc(state_size, 1);
    r->tmp = (uint8_t *)malloc(rle_bound(state_size));
    r->cap = budget_bytes;
    r->ring = (uint8_t *)malloc(budget_bytes);
    r->have_cur = 0;
    r->n = 0; r->head = 0; r->used = 0;
    r->max_entries = 8192;
    r->ent_off = (size_t *)calloc(r->max_entries, sizeof(size_t));
    r->ent_len = (size_t *)calloc(r->max_entries, sizeof(size_t));
}

void rewind_free(rewind_buf *r) {
    free(r->cur); free(r->tmp); free(r->ring); free(r->ent_off); free(r->ent_len);
    memset(r, 0, sizeof *r);
}

void rewind_reset(rewind_buf *r) { r->n = 0; r->have_cur = 0; r->used = 0; r->head = 0; }

/* entries are a FIFO of deltas in a circular byte arena; oldest dropped when full */
static void drop_oldest(rewind_buf *r) {
    if (!r->n) return;
    size_t first = (r->head + r->max_entries - r->n) % r->max_entries;
    r->used -= r->ent_len[first];
    r->n--;
}

void rewind_push(rewind_buf *r, const uint8_t *state) {
    if (!r->ring) return;
    if (!r->have_cur) { memcpy(r->cur, state, r->state_size); r->have_cur = 1; return; }
    size_t len = rle_xor_encode(state, r->cur, r->state_size, r->tmp);
    if (len > r->cap / 4) { memcpy(r->cur, state, r->state_size); rewind_reset(r); r->have_cur = 1; return; }
    while (r->n && (r->used + len > r->cap || r->n >= r->max_entries - 1)) drop_oldest(r);
    /* allocate contiguous space after the newest entry, wrapping to 0 if needed */
    size_t off = 0;
    if (r->n) {
        size_t last = (r->head + r->max_entries - 1) % r->max_entries;
        off = r->ent_off[last] + r->ent_len[last];
        if (off + len > r->cap) off = 0;
        /* drop entries that overlap [off, off+len) */
        for (;;) {
            if (!r->n) break;
            size_t first = (r->head + r->max_entries - r->n) % r->max_entries;
            size_t fo = r->ent_off[first], fl = r->ent_len[first];
            int overlap = !(fo + fl <= off || fo >= off + len);
            if (!overlap) break;
            drop_oldest(r);
        }
    }
    memcpy(r->ring + off, r->tmp, len);
    r->ent_off[r->head] = off; r->ent_len[r->head] = len;
    r->head = (r->head + 1) % r->max_entries;
    r->n++; r->used += len;
    memcpy(r->cur, state, r->state_size);
}

int rewind_pop(rewind_buf *r, uint8_t *state_out) {
    if (!r->n || !r->have_cur) return 0;
    size_t last = (r->head + r->max_entries - 1) % r->max_entries;
    rle_xor_decode(r->ring + r->ent_off[last], r->ent_len[last], r->cur, r->state_size);
    r->used -= r->ent_len[last];
    r->head = last; r->n--;
    memcpy(state_out, r->cur, r->state_size);
    return 1;
}
