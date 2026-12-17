#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/c64.h"
#include "../src/media.h"
static void lg(const char*s){fprintf(stderr,"[c64] %s\n",s);}
static c64 M;
static void dump(const char*fn){FILE*f=fopen(fn,"wb");fprintf(f,"P6 %d %d 255\n",C64_FB_W,C64_FB_H);for(int i=0;i<C64_FB_W*C64_FB_H;i++){uint32_t p=M.fb[i];fputc(p>>16,f);fputc(p>>8,f);fputc(p,f);}fclose(f);}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); static uint8_t buf[300000]; size_t n=fread(buf,1,sizeof buf,f); fclose(f);
  c64_media md; if(media_c64_open(buf,n,"t64",&md)){puts("bad media");return 1;}
  int gi=media_c64_pick_game(&md); c64_file*g=&md.files[gi];
  printf("game '%s' load %04x len %d sys %d\n",g->name,g->load,g->len,media_c64_sys_addr(g));
  M.log=lg; c64_init(&M,0,44100); M.trace_pages=getenv("TRACE")!=0;
  int end=c64_load_prg(&M,g->data,g->len,0,g->load);
  c64_start_basic_sys(&M,(uint16_t)media_c64_sys_addr(g),(uint16_t)end);
  int frames=atoi(argv[2]);
  // script: argv[3..] = "frame:key:down"
  for(int fr=0;fr<frames;fr++){
    for(int a=3;a<argc;a++){int af,k,d; char t; if(sscanf(argv[a],"%d:%x:%d",&af,&k,&d)==3&&af==fr){ if(k>=0x100) M.joy2=(uint8_t)(d?(k&0xff):0); else c64_key(&M,k,d);} 
      if(sscanf(argv[a],"shot%d",&af)==1&&af==fr){char fn[64];sprintf(fn,"/tmp/shot_%05d.ppm",fr);dump(fn);} }
    M.sid.out_len=0;
    c64_run_frame(&M);
    { static FILE*wf; if(!wf) wf=fopen("/tmp/c64.raw","wb"); for(int i=0;i<M.sid.out_len;i++){ short v=(short)(M.sid.out[i]*32000); fwrite(&v,2,1,wf);} }
  }
  printf("pc=%04x frame=%llu d011=%02x d016=%02x d018=%02x dd00=%02x port=%02x\n",M.cpu.pc,(unsigned long long)M.frame,M.vic[0x11],M.vic[0x16],M.vic[0x18],M.cia2.pra,M.port);
  dump("/tmp/last.ppm");
  FILE*o=fopen("/tmp/c64ram.bin","wb");fwrite(M.ram,1,65536,o);fclose(o);
}
