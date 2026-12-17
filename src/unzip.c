/* Minimal ZIP reader + DEFLATE decoder (RFC 1951), written for the Force 7 extractor.
 * Lets users point the launcher at the archives they already have (including zips inside zips). */
#include "unzip.h"
#include <stdlib.h>
#include <string.h>

typedef struct { const uint8_t *in; size_t in_len, pos; uint32_t bits; int nbits; uint8_t *out; size_t out_len, out_cap; int err; } inf;

static int getbit(inf *s) {
    if (!s->nbits) { if (s->pos >= s->in_len) { s->err = 1; return 0; } s->bits = s->in[s->pos++]; s->nbits = 8; }
    int b = s->bits & 1; s->bits >>= 1; s->nbits--; return b;
}
static int getbits(inf *s, int n) { int v = 0; for (int i = 0; i < n; i++) v |= getbit(s) << i; return v; }
static void put(inf *s, uint8_t b) {
    if (s->out_len >= s->out_cap) { s->out_cap = s->out_cap ? s->out_cap * 2 : 65536; s->out = (uint8_t *)realloc(s->out, s->out_cap); }
    s->out[s->out_len++] = b;
}

typedef struct { uint16_t count[16], sym[288]; } huff;
static void build(huff *h, const uint8_t *len, int n) {
    uint16_t offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
}
static int decode(inf *s, const huff *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= getbit(s);
        int c = h->count[l];
        if (code - c < first) return h->sym[index + (code - first)];
        index += c; first += c; first <<= 1; code <<= 1;
        if (s->err) return -1;
    }
    s->err = 1; return -1;
}

static const uint16_t lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static int codes(inf *s, const huff *lh, const huff *dh) {
    for (;;) {
        int sym = decode(s, lh);
        if (sym < 0 || s->err) return -1;
        if (sym < 256) put(s, (uint8_t)sym);
        else if (sym == 256) return 0;
        else {
            sym -= 257;
            if (sym >= 29) return -1;
            int len = lbase[sym] + getbits(s, lext[sym]);
            int ds = decode(s, dh);
            if (ds < 0 || ds >= 30) return -1;
            size_t dist = dbase[ds] + (size_t)getbits(s, dext[ds]);
            if (dist > s->out_len) return -1;
            for (int i = 0; i < len; i++) put(s, s->out[s->out_len - dist]);
        }
    }
}

static int inflate_raw(inf *s) {
    int last;
    do {
        last = getbit(s);
        int type = getbits(s, 2);
        if (type == 0) {
            s->nbits = 0;
            if (s->pos + 4 > s->in_len) return -1;
            unsigned len = s->in[s->pos] | (s->in[s->pos + 1] << 8);
            s->pos += 4;
            if (s->pos + len > s->in_len) return -1;
            for (unsigned i = 0; i < len; i++) put(s, s->in[s->pos++]);
        } else if (type == 1) {
            huff lh, dh; uint8_t l[288];
            int i = 0;
            for (; i < 144; i++) l[i] = 8;
            for (; i < 256; i++) l[i] = 9;
            for (; i < 280; i++) l[i] = 7;
            for (; i < 288; i++) l[i] = 8;
            build(&lh, l, 288);
            for (i = 0; i < 30; i++) l[i] = 5;
            build(&dh, l, 30);
            if (codes(s, &lh, &dh)) return -1;
        } else if (type == 2) {
            static const uint8_t ord[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            int hlit = getbits(s, 5) + 257, hdist = getbits(s, 5) + 1, hclen = getbits(s, 4) + 4;
            uint8_t l[320] = {0};
            for (int i = 0; i < hclen; i++) l[ord[i]] = (uint8_t)getbits(s, 3);
            huff ch; build(&ch, l, 19);
            int n = 0;
            memset(l, 0, sizeof l);
            while (n < hlit + hdist) {
                int sym = decode(s, &ch);
                if (sym < 0) return -1;
                if (sym < 16) l[n++] = (uint8_t)sym;
                else {
                    int rep = 0; uint8_t val = 0;
                    if (sym == 16) { if (!n) return -1; val = l[n - 1]; rep = 3 + getbits(s, 2); }
                    else if (sym == 17) rep = 3 + getbits(s, 3);
                    else rep = 11 + getbits(s, 7);
                    if (n + rep > hlit + hdist) return -1;
                    while (rep--) l[n++] = val;
                }
            }
            huff lh, dh;
            build(&lh, l, hlit);
            build(&dh, l + hlit, hdist);
            if (codes(s, &lh, &dh)) return -1;
        } else return -1;
        if (s->err) return -1;
    } while (!last);
    return 0;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24)); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

int zip_list(const uint8_t *z, size_t len, zip_entry *out, int max) {
    if (len < 22) return -1;
    size_t e = len - 22;
    size_t lim = len > 65557 ? len - 65557 : 0;
    while (e > lim && rd32(z + e) != 0x06054b50) e--;
    if (rd32(z + e) != 0x06054b50) return -1;
    int n = rd16(z + e + 10);
    size_t cd = rd32(z + e + 16);
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        if (cd + 46 > len || rd32(z + cd) != 0x02014b50) break;
        int method = rd16(z + cd + 10);
        uint32_t csize = rd32(z + cd + 20), usize = rd32(z + cd + 24);
        int nlen = rd16(z + cd + 28), xlen = rd16(z + cd + 30), clen = rd16(z + cd + 32);
        uint32_t lho = rd32(z + cd + 42);
        zip_entry *ze = &out[k];
        int cl = nlen < 255 ? nlen : 255;
        memcpy(ze->name, z + cd + 46, (size_t)cl); ze->name[cl] = 0;
        ze->method = method; ze->csize = csize; ze->usize = usize;
        if (lho + 30 <= len) ze->data_off = lho + 30 + rd16(z + lho + 26) + rd16(z + lho + 28);
        else ze->data_off = 0;
        if (ze->data_off && ze->data_off + csize <= len) k++;
        cd += 46 + (size_t)nlen + xlen + clen;
    }
    return k;
}

uint8_t *zip_extract(const uint8_t *z, size_t len, const zip_entry *ze, size_t *out_len) {
    (void)len;
    if (ze->method == 0) {
        uint8_t *o = (uint8_t *)malloc(ze->csize ? ze->csize : 1);
        memcpy(o, z + ze->data_off, ze->csize);
        *out_len = ze->csize;
        return o;
    }
    if (ze->method != 8) return NULL;
    inf s; memset(&s, 0, sizeof s);
    s.in = z + ze->data_off; s.in_len = ze->csize;
    if (inflate_raw(&s)) { free(s.out); return NULL; }
    *out_len = s.out_len;
    return s.out;
}
