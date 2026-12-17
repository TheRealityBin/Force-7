#ifndef UNZIP_H
#define UNZIP_H
#include <stdint.h>
#include <stddef.h>
typedef struct { char name[256]; int method; uint32_t csize, usize; size_t data_off; } zip_entry;
int zip_list(const uint8_t *z, size_t len, zip_entry *out, int max);
uint8_t *zip_extract(const uint8_t *z, size_t len, const zip_entry *ze, size_t *out_len);
#endif
