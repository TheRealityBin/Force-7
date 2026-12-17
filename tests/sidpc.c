#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/c64.h"
#include "../src/media.h"
static c64 M; static unsigned cnt[65536][32];
static void hook(void*u,int r,uint8_t v,uint16_t pc,uint64_t cy){ cnt[pc][r]++; }
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); static uint8_t buf[300000]; size_t n=fread(buf,1,sizeof buf,f); fclose(f);
  c64_media md; media_c64_open(buf,n,"t64",&md); c64_file*g=&md.files[media_c64_pick_game(&md)];
  c64_init(&M,0,44100); int end=c64_load_prg(&M,g->data,g->len,0,g->load); c64_start_basic_sys(&M,(uint16_t)media_c64_sys_addr(g),(uint16_t)end);
  M.sid_hook=hook;
  int frames=atoi(argv[2]);
  for(int fr=0;fr<frames;fr++){ if(fr==700)c64_key(&M,0x3c,1); if(fr==705)c64_key(&M,0x3c,0);
    if(fr>1000){ M.joy2 = (fr/40)%2 ? 0x10 : 0; M.joy2 |= ((fr/100)%4==0)?8:((fr/100)%4==1)?2:((fr/100)%4==2)?4:1; }
    c64_run_frame(&M); M.sid.out_len=0; }
  for(int pc=0;pc<65536;pc++){ int any=0; for(int r=0;r<32;r++) if(cnt[pc][r]) any=1; if(!any) continue; printf("%04x:",pc); for(int r=0;r<32;r++) if(cnt[pc][r]) printf(" r%02x=%u",r,cnt[pc][r]); printf("\n"); }
}
