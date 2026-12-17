#include <stdio.h>
#include <stdlib.h>
#include "../src/cpu6502.h"
static uint8_t mem[65536];
static uint8_t r(void*c,uint16_t a){(void)c;return mem[a];}
static void w(void*c,uint16_t a,uint8_t v){(void)c;mem[a]=v;}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); fread(mem,1,65536,f); fclose(f);
  cpu6502 c={0}; c.rd=r;c.wr=w; c.pc=0x400; c.s=0xfd; c.p=0x24;
  uint16_t last=0xffff; long n=0;
  for(;;){ uint16_t pc=c.pc; cpu_step(&c); n++; if(c.pc==pc){ printf("trap at %04x after %ld instr, %llu cycles\n",pc,n,(unsigned long long)c.cycles); return 0;} if(n>200000000){puts("timeout");return 1;} }
}
