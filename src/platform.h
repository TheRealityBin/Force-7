/* Services the platform layer (Win32, or the headless test host) provides to the app. */
#ifndef PLATFORM_H
#define PLATFORM_H
#include <stdint.h>

int plat_midi_count(void);
const char *plat_midi_name(int i);
int plat_midi_open(int i);                 /* 0 ok */
void plat_midi_close(void);
void plat_midi_send(uint8_t st, uint8_t d1, uint8_t d2);
void plat_set_fullscreen(int on);
void plat_quit(void);
/* directory listing: calls cb for every regular file (full path) */
void plat_list_dir(const char *dir, void (*cb)(void *user, const char *path), void *user);
void plat_mkdir(const char *dir);
int plat_copy_file(const char *src, const char *dst);
#endif
