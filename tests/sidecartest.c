#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/sidecar.h"
#include "../src/media.h"
static sidecar S;
int main(){ FILE*f=fopen("/home/claude/f7/in_c64/FORCE7.T64","rb"); static uint8_t b[300000]; size_t n=fread(b,1,sizeof b,f); fclose(f);
 c64_media md; media_c64_open(b,n,"t64",&md); c64_file*g=&md.files[media_c64_pick_game(&md)];
 static uint8_t prg[70000]; prg[0]=1; prg[1]=8; memcpy(prg+2,g->data,g->len);
 if(sidecar_init(&S,prg,g->len+2,2064,0x122a,0x1296,0,0,0x1786,0)){puts("init fail");return 1;}
 FILE*o=fopen("/tmp/sidecar.raw","wb"); static float buf[736];
 for(int fr=0;fr<60*14;fr++){
   if(fr==120) sidecar_event(&S,SC_SHOT,0); if(fr==180) sidecar_event(&S,SC_SHOT,6); if(fr==240) sidecar_event(&S,SC_HIT,2);
   if(fr==300) sidecar_event(&S,SC_RESCUE,0); if(fr==420) sidecar_event(&S,SC_TELEPORT,0); if(fr==540) sidecar_event(&S,SC_SELECT,0); if(fr==660) sidecar_event(&S,SC_HIT,6);
   sidecar_render(&S,buf,736); for(int i=0;i<736;i++){ short v=(short)(buf[i]*32000); fwrite(&v,2,1,o);} }
 fclose(o); printf("pc after=%04x jammed=%d\n",S.m->cpu.pc,S.m->cpu.jammed); }
