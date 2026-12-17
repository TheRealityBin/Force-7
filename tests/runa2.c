#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/apple2.h"
#include "../src/media.h"
static void lg(const char*s){fprintf(stderr,"[a2] %s\n",s);}
static apple2 M; static long spk; static void sh(void*u,uint64_t c){(void)u;(void)c;spk++;}
static void dump(const char*fn){FILE*f=fopen(fn,"wb");fprintf(f,"P6 %d %d 255\n",A2_FB_W,A2_FB_H);for(int i=0;i<A2_FB_W*A2_FB_H;i++){uint32_t p=M.fb[i];fputc(p>>16,f);fputc(p>>8,f);fputc(p,f);}fclose(f);}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"rb"); static uint8_t buf[300000]; size_t n=fread(buf,1,sizeof buf,f); fclose(f);
  static uint8_t dsk[143360]; int woz=!memcmp(buf,"WOZ",3); if(!woz){ if(media_a2_normalise(buf,n,"dsk",dsk)){puts("bad");return 1;} printf("identify=%d\n",media_a2_identify(dsk)); }
  M.log=lg; a2_init(&M,44100); M.speaker_hook=sh; M.trace=getenv("TRACE")?atoi(getenv("TRACE")):0; if(getenv("SKIP")){M.bp_from[0]=0x0a1d;M.bp_to[0]=0x0a20;M.n_bp=1;} if(woz){ if(a2_insert_woz(&M,buf,n)) {puts("woz fail");return 1;} } else a2_insert_disk(&M,dsk); a2_boot(&M);
  int frames=atoi(argv[2]);
  FILE*wf=fopen("/tmp/a2.raw","wb");
  for(int fr=0;fr<frames;fr++){
    for(int a=3;a<argc;a++){int af,k,d; if(sscanf(argv[a],"%d:%x:%d",&af,&k,&d)==3&&af==fr){ if(k>=0x100){ if(k==0x100) M.buttons=(uint8_t)d; else if(k<0x104) M.paddle[k-0x101]=(uint8_t)d;} else if(d) a2_key(&M,(uint8_t)k); else a2_key_release(&M);} 
      if(sscanf(argv[a],"shot%d",&af)==1&&af==fr){char fn[64];sprintf(fn,"/tmp/a2s_%05d.ppm",fr);dump(fn);} }
    M.audio_len=0; a2_run_frame(&M); if(fr%100==99){fprintf(stderr,"frame %d spk %ld pc %04x motor %d trk %d reads %u\n",fr,spk,M.cpu.pc,M.disk.motor,M.disk.phase/2,M.disk.reads_last); spk=0;}
    for(int i=0;i<M.audio_len;i++){short v=(short)(M.audio[i]*32000);fwrite(&v,2,1,wf);}
  }
  fclose(wf);
  printf("pc=%04x frame=%llu text=%d hires=%d dhires=%d col80=%d page2=%d mixed=%d store80=%d trk=%d jam=%d\n",M.cpu.pc,(unsigned long long)M.frame,M.text,M.hires,M.dhires,M.col80,M.page2,M.mixed,M.store80,M.disk.phase/2,M.cpu.jammed);
  dump("/tmp/a2last.ppm");
  FILE*o=fopen("/tmp/a2main.bin","wb");fwrite(M.main,1,65536,o);fclose(o);
  o=fopen("/tmp/a2aux.bin","wb");fwrite(M.aux,1,65536,o);fclose(o);
}
