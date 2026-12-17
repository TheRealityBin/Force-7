#include <stdio.h>
#include <stdlib.h>
#include "../src/unzip.h"
#include "../src/media.h"
int main(int c,char**v){ FILE*f=fopen(v[1],"rb"); static uint8_t b[1<<20]; size_t n=fread(b,1,sizeof b,f); fclose(f);
 zip_entry e[64]; int k=zip_list(b,n,e,64); for(int i=0;i<k;i++){ size_t ol; uint8_t*o=zip_extract(b,n,&e[i],&ol); printf("%s m%d %u -> %zu crc %08x\n",e[i].name,e[i].method,e[i].usize,o?ol:0,o?crc32_buf(o,ol):0);
  if(o){ zip_entry e2[8]; int k2=zip_list(o,ol,e2,8); for(int j=0;j<k2;j++){ size_t l2; uint8_t*o2=zip_extract(o,ol,&e2[j],&l2); printf("   %s %zu crc %08x\n",e2[j].name,o2?l2:0,o2?crc32_buf(o2,l2):0);} } } }
