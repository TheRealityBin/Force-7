/* Force 7 recomp - platform independent application layer (launcher, options, saves, rewind, input). */
#ifndef APP_H
#define APP_H
#include <stdint.h>

enum appkey {
    AK_NONE = 0, AK_UP, AK_DOWN, AK_LEFT, AK_RIGHT, AK_RETURN, AK_ESCAPE, AK_SPACE, AK_BACKSPACE, AK_TAB,
    AK_LSHIFT, AK_RSHIFT, AK_LCTRL, AK_RCTRL, AK_LALT, AK_RALT, AK_HOME, AK_END, AK_PAUSE, AK_DELETE, AK_INSERT,
    AK_F1, AK_F2, AK_F3, AK_F4, AK_F5, AK_F6, AK_F7, AK_F8, AK_F9, AK_F10, AK_F11, AK_F12,
    AK_A, AK_Z = AK_A + 25, AK_0, AK_9 = AK_0 + 9,
    AK_MINUS, AK_EQUALS, AK_LBRACKET, AK_RBRACKET, AK_SEMICOLON, AK_QUOTE, AK_COMMA, AK_PERIOD, AK_SLASH, AK_BACKSLASH, AK_BACKQUOTE,
    AK_PGUP, AK_PGDN,
    AK_COUNT
};

typedef struct {
    int connected;
    float lx, ly;          /* -1..1, y up positive */
    int up, down, left, right, a, b, x, y, lb, rb, start, back, ls, rs;
    float lt, rt;          /* 0..1 */
} app_pad;

int app_init(const char *base_dir, int argc, char **argv);
void app_shutdown(void);
void app_key(int key, int down);
void app_char(int ch);                 /* typed character (for Apple II keyboard / text) */
void app_pad_state(const app_pad *p);
void app_drop_file(const char *path);
void app_frame(void);                  /* advance one display frame */
const uint32_t *app_video(int *w, int *h, float *aspect);
const float *app_audio(int *n);        /* mono samples produced by the last frame */
double app_frame_rate(void);
int app_wants_quit(void);
int app_audio_rate(void);
int app_fullscreen_pref(void);
int app_window_scale(void);
#endif
