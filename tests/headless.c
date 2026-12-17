/* Linux headless host for the app layer: scripted input, dumps frames/audio for verification */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include "../src/app.h"
#include "../src/platform.h"
void app_debug_poke(uint16_t a, uint8_t v); void app_debug_pc(uint16_t pc);
int plat_midi_count(void){return 1;}
const char*plat_midi_name(int i){(void)i;return "TEST MIDI";}
static FILE*midilog;
int plat_midi_open(int i){(void)i; midilog=fopen("/tmp/midi.log","w"); return 0;}
void plat_midi_close(void){ if(midilog) fclose(midilog); midilog=NULL; }
void plat_midi_send(uint8_t a,uint8_t b,uint8_t c){ if(midilog) fprintf(midilog,"%02x %02x %02x\n",a,b,c); }
void plat_set_fullscreen(int on){(void)on;}
void plat_quit(void){}
void plat_list_dir(const char*dir,void(*cb)(void*,const char*),void*u){ DIR*d=opendir(dir); if(!d)return; struct dirent*e; while((e=readdir(d))){ if(e->d_name[0]=='.')continue; char p[600]; snprintf(p,sizeof p,"%s/%s",dir,e->d_name); struct stat st; if(stat(p,&st)==0&&S_ISREG(st.st_mode)) cb(u,p);} closedir(d);}
void plat_mkdir(const char*d){ mkdir(d,0755); }
int plat_copy_file(const char*a,const char*b){ FILE*f=fopen(a,"rb"),*g=fopen(b,"wb"); if(!f||!g)return -1; int c; while((c=fgetc(f))!=EOF)fputc(c,g); fclose(f); fclose(g); return 0;}
static void dump(const char*fn){int w,h;float asp;const uint32_t*p=app_video(&w,&h,&asp);FILE*f=fopen(fn,"wb");fprintf(f,"P6 %d %d 255\n",w,h);for(int i=0;i<w*h;i++){fputc(p[i]>>16,f);fputc(p[i]>>8,f);fputc(p[i],f);}fclose(f);}
int main(int argc,char**argv){
  app_init(argv[1], argc-2, argv+2);
  FILE*wf=fopen("/tmp/app.raw","wb");
  int frames=atoi(argv[2]);
  // script from env SCRIPT: "frame:key:down,..." keys numeric appkey ; "frame:shot"
  const char*sc=getenv("SCRIPT");
  for(int f=0;f<frames;f++){
    if(sc){ char buf[4096]; snprintf(buf,sizeof buf,"%s",sc); for(char*t=strtok(buf,",");t;t=strtok(NULL,",")){ int fr,k,d; char w[16]; if(sscanf(t,"%d:shot",&fr)==1 && strstr(t,"shot") && fr==f){char fn[64];sprintf(fn,"/tmp/app_%05d.ppm",f);dump(fn);} else if(sscanf(t,"%d:c%d",&fr,&k)==2 && strstr(t,":c") && fr==f) app_char(k); else if(sscanf(t,"%d:j%x",&fr,&k)==2&&strstr(t,":j")&&fr==f) app_debug_pc((uint16_t)k); else if(sscanf(t,"%d:p%x=%x",&fr,&k,&d)==3&&strstr(t,":p")&&fr==f) app_debug_poke((uint16_t)k,(uint8_t)d); else if(sscanf(t,"%d:%d:%d",&fr,&k,&d)==3&&fr==f) app_key(k,d); (void)w;} }
    app_frame(); int n; const float*a=app_audio(&n); for(int i=0;i<n;i++){short v=(short)(a[i]*32000);fwrite(&v,2,1,wf);}
    if(app_wants_quit())break;
  }
  fclose(wf); dump("/tmp/app_last.ppm"); app_shutdown(); return 0; }
