#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/apple2.h"
static apple2 M;
int main(int c,char**v){ FILE*f=fopen(v[1],"rb"); static uint8_t b[400000]; size_t n=fread(b,1,sizeof b,f); fclose(f);
 a2_init(&M,44100); if(a2_insert_woz(&M,b,n)){puts("fail");return 1;}
 M.disk.motor=1; M.disk.phase=0;
 // poll like RWTS: read $C0EC every 7 cycles, print bytes with bit7 when they are first seen after a non-full read
 extern uint8_t a2_test_read(apple2*); 
 int prevfull=0, k=0; 
 for(long t=0;t<200000 && k<400;t+=7){ M.cpu.cycles=t; uint8_t v=a2_test_read(&M); if(v&0x80){ if(!prevfull){ printf("%02x ",v); k++; } prevfull=1;} else prevfull=0; }
 puts(""); }
