#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/c64.h"
#include "../src/media.h"
static c64 M; static int fr;
static void tr(void*u,uint16_t pc){ uint8_t op=M.ram[pc]; if(op==0x20||op==0x4c){ uint16_t t=M.ram[pc+1]|M.ram[pc+2]<<8; if(t>=0x3000&&t<0x3400 && !(pc>=0x3000&&pc<0x3400)) printf("f%d %04x -> %04x A=%02x X=%02x Y=%02x\n",fr,pc,t,M.cpu.a,M.cpu.x,M.cpu.y);} }
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); static uint8_t buf[300000]; size_t n=fread(buf,1,sizeof buf,f); fclose(f);
  c64_media md; media_c64_open(buf,n,"t64",&md); c64_file*g=&md.files[media_c64_pick_game(&md)];
  c64_init(&M,0,44100); int end=c64_load_prg(&M,g->data,g->len,0,g->load); c64_start_basic_sys(&M,(uint16_t)media_c64_sys_addr(g),(uint16_t)end);
  M.bp_from[0]=0x122a;M.bp_to[0]=0x1296;M.n_bp=1;
  int frames=atoi(argv[2]);
  for(fr=0;fr<frames;fr++){ if(fr==900) M.trace_fn=tr;
    if(fr>1000){ int ph=(fr/60)%8; M.joy2=(uint8_t)((ph&1?16:0)|(ph<2?8:ph<4?2:ph<6?4:1)); }
    c64_run_frame(&M); M.sid.out_len=0; }
}
