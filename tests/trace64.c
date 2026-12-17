#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/cpu6502.h"
static uint8_t ram[65536]; static uint8_t io[4096];
static int port=0x37;
static int romvis(uint16_t a){ int l=port&7; if(a>=0xa000&&a<0xc000) return (l&3)==3; if(a>=0xe000) return (l&2)!=0; return 0;}
static int iovis(uint16_t a){ int l=port&7; return a>=0xd000&&a<0xe000 && (l&3)!=0 && (l&4);}
static long iow[4096];
static uint8_t r(void*c,uint16_t a){ if(a==1)return port; if(iovis(a)){ if(a==0xd012) return rand(); return io[a-0xd000];} return ram[a];}
static void w(void*c,uint16_t a,uint8_t v){ if(a==1){port=v;return;} if(iovis(a)){io[a-0xd000]=v;iow[a-0xd000]++;return;} ram[a]=v;}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); uint8_t b[70000]; int n=fread(b,1,70000,f); fclose(f);
  int la=0x801; memcpy(ram+la,b,n); int e=la+n; ram[0x2b]=1;ram[0x2c]=8; for(int k=0x2d;k<0x33;k+=2){ram[k]=e&255;ram[k+1]=e>>8;} ram[0xae]=e&255;ram[0xaf]=e>>8;
  cpu6502 c={0}; c.rd=r;c.wr=w; c.pc=strtol(argv[2],0,16); c.s=0xf6; c.p=0x24;
  long max=strtol(argv[3],0,10);
  for(long i=0;i<max;i++){ uint16_t pc=c.pc;
    if(romvis(pc)){ printf("ROM exec at %04x (port %02x) after %ld instr, prev SP %02x\n",pc,port,i,c.s); break;}
    if(pc<0x0800 || pc>=0x0a00 && i>0 && pc<0xc000 && 0){}
    { static int seen[256]; if(!seen[pc>>8]){seen[pc>>8]=1; printf("enter page %04x at instr %ld port %02x\n",pc,i,port);} }
    cpu_step(&c);
    if(c.jammed){printf("JAM at %04x\n",c.pc);break;}
  }
  printf("pc=%04x port=%02x\n",c.pc,port);
  for(int i=0;i<4096;i++) if(iow[i]) printf("io %04x x%ld = %02x\n",0xd000+i,iow[i],io[i]);
  f=fopen("/tmp/ram64.bin","wb"); fwrite(ram,1,65536,f); fclose(f);
}
