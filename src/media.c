#include "media.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

uint32_t crc32_buf(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

static int ieq(const char *a, const char *b) {
    while (*a && *b) { if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0; a++; b++; }
    return *a == *b;
}

static void add_file(c64_media *m, const char *name, int nlen, uint16_t load, const uint8_t *d, int len) {
    if (m->n >= 64 || len <= 0) return;
    c64_file *f = &m->files[m->n++];
    int k = 0;
    for (int i = 0; i < nlen && i < 16; i++) { uint8_t ch = (uint8_t)name[i]; if (ch == 0xa0 || ch == 0) break; f->name[k++] = (char)ch; }
    while (k > 0 && f->name[k - 1] == ' ') k--;
    f->name[k] = 0;
    f->load = load;
    f->data = (uint8_t *)malloc((size_t)len);
    memcpy(f->data, d, (size_t)len);
    f->len = len;
}

static int parse_t64(const uint8_t *p, size_t len, c64_media *m) {
    if (len < 64 || memcmp(p, "C64", 3)) return -1;
    int maxe = p[34] | (p[35] << 8);
    if (maxe <= 0 || maxe > 1000) maxe = 30;
    for (int i = 0; i < maxe; i++) {
        size_t e = 64 + (size_t)i * 32;
        if (e + 32 > len) break;
        if (p[e] == 0) continue;
        uint16_t s = (uint16_t)(p[e + 2] | (p[e + 3] << 8)), en = (uint16_t)(p[e + 4] | (p[e + 5] << 8));
        uint32_t off = (uint32_t)(p[e + 8] | (p[e + 9] << 8) | (p[e + 10] << 16) | ((uint32_t)p[e + 11] << 24));
        int flen = (int)en - (int)s;
        if (flen <= 0 || off >= len) continue;
        if (off + (size_t)flen > len) flen = (int)(len - off); /* common T64 end-address bug */
        add_file(m, (const char *)p + e + 16, 16, s, p + off, flen);
    }
    return m->n ? 0 : -1;
}

static long d64_off(int t, int s) {
    static const int spt[41] = {0, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 19, 19, 19, 19, 19, 19, 19, 18, 18, 18, 18, 18, 18, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17};
    if (t < 1 || t > 40 || s >= spt[t]) return -1;
    long o = 0;
    for (int i = 1; i < t; i++) o += spt[i];
    return (o + s) * 256;
}

static int parse_d64(const uint8_t *p, size_t len, c64_media *m) {
    if (len != 174848 && len != 175531 && len != 196608 && len != 197376) return -1;
    int t = 18, s = 1, guard = 0;
    while (t && guard++ < 40) {
        long o = d64_off(t, s);
        if (o < 0 || (size_t)o + 256 > len) break;
        const uint8_t *sec = p + o;
        for (int e = 0; e < 8; e++) {
            const uint8_t *de = sec + e * 32;
            if ((de[2] & 7) != 2) continue; /* PRG */
            int ft = de[3], fs = de[4];
            uint8_t *buf = (uint8_t *)malloc(200000); int bl = 0, g2 = 0;
            while (ft && g2++ < 800) {
                long fo = d64_off(ft, fs);
                if (fo < 0 || (size_t)fo + 256 > len) break;
                const uint8_t *b = p + fo;
                int n = b[0] ? 254 : (b[1] >= 1 ? b[1] - 1 : 0);
                memcpy(buf + bl, b + 2, (size_t)n); bl += n;
                ft = b[0]; fs = b[1];
            }
            if (bl > 2) add_file(m, (const char *)de + 5, 16, (uint16_t)(buf[0] | (buf[1] << 8)), buf + 2, bl - 2);
            free(buf);
        }
        t = sec[0]; s = sec[1];
    }
    return m->n ? 0 : -1;
}

int media_c64_open(const uint8_t *img, size_t len, const char *ext, c64_media *out) {
    memset(out, 0, sizeof *out);
    if (parse_t64(img, len, out) == 0) return 0;
    if (parse_d64(img, len, out) == 0) return 0;
    if (ext && (ieq(ext, "prg") || ieq(ext, "p00"))) {
        size_t o = (len > 26 && !memcmp(img, "C64File", 7)) ? 26 : 0;
        if (len < o + 3) return -1;
        add_file(out, "PRG", 3, (uint16_t)(img[o] | (img[o + 1] << 8)), img + o + 2, (int)(len - o - 2));
        return 0;
    }
    return -1;
}

int media_c64_sys_addr(const c64_file *f) {
    if (f->load != 0x0801 || f->len < 8) return -1;
    for (int i = 4; i < f->len - 1 && i < 80; i++) {
        if (f->data[i] == 0x9e) { /* SYS token */
            int j = i + 1, v = 0, digits = 0;
            while (j < f->len && (f->data[j] == ' ' || f->data[j] == '(')) j++;
            while (j < f->len && f->data[j] >= '0' && f->data[j] <= '9') { v = v * 10 + (f->data[j] - '0'); j++; digits++; }
            if (digits) return v;
        }
        if (f->data[i] == 0 && i > 5) break;
    }
    return -1;
}

int media_c64_pick_game(const c64_media *m) {
    int best = -1, bestlen = 0;
    for (int i = 0; i < m->n; i++) {
        const c64_file *f = &m->files[i];
        int named = 0;
        char up[17]; int k;
        for (k = 0; f->name[k]; k++) up[k] = (char)toupper((unsigned char)f->name[k]);
        up[k] = 0;
        if (strstr(up, "FORCE") && !strstr(up, "PIC") && !strstr(up, "NOTE") && !strstr(up, "DOC")) named = 1;
        int score = f->len + (named ? 1000000 : 0);
        if (media_c64_sys_addr(f) < 0) score -= 500000;
        if (score > bestlen) { bestlen = score; best = i; }
    }
    return best;
}

void media_c64_free(c64_media *m) { for (int i = 0; i < m->n; i++) free(m->files[i].data); m->n = 0; }

static const uint8_t dos2prodos[16] = {0, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 15};

int media_a2_normalise(const uint8_t *img, size_t len, const char *ext, uint8_t *out) {
    const size_t SZ = 143360;
    size_t off = 0;
    if (len >= 64 && !memcmp(img, "2IMG", 4)) {
        off = (size_t)(img[24] | (img[25] << 8) | (img[26] << 16) | ((uint32_t)img[27] << 24));
        int fmt = img[12];
        if (off + SZ > len) return -1;
        if (fmt == 1) { /* ProDOS order -> DOS order */
            for (int t = 0; t < 35; t++) for (int s = 0; s < 16; s++) memcpy(out + (t * 16 + s) * 256, img + off + (t * 16 + dos2prodos[s]) * 256, 256);
            return 0;
        }
        memcpy(out, img + off, SZ);
        return 0;
    }
    if (len == SZ || len == SZ + 3) off = 0;                 /* plain / over-dumped */
    else if (len == SZ + 128 || len == SZ + 128 + 3) off = 128; /* emulator header ("DSK5A2EM" etc.) */
    else if (len == SZ + 256) off = 128;                   /* header + padding */
    else return -1;
    if (ext && ieq(ext, "po")) {
        for (int t = 0; t < 35; t++) for (int s = 0; s < 16; s++) memcpy(out + (t * 16 + s) * 256, img + off + (t * 16 + dos2prodos[s]) * 256, 256);
    } else memcpy(out, img + off, SZ);
    return 0;
}

static int has_text(const uint8_t *d, size_t n, const char *s) {
    size_t l = strlen(s);
    for (size_t i = 0; i + l <= n; i++) {
        size_t k = 0;
        while (k < l && (d[i + k] & 0x7f) == (uint8_t)s[k]) k++;
        if (k == l) return 1;
    }
    return 0;
}

int media_a2_identify(const uint8_t *dsk) {
    if (!has_text(dsk, 143360, "PLANT@COMMAND")) return 0;
    int empty = 1;
    for (int i = 29 * 4096; i < 35 * 4096; i++) if (dsk[i]) { empty = 0; break; }
    return empty ? 2 : 1;
}
