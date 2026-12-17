/* Sound routing: original SID / Apple speaker, or translation of the game's sound writes to
 * FM synthesis (AdLib / Sound Blaster OPL2) and General MIDI.  Music and sound effects can be
 * sent to different devices, using the writer address of each SID register write to tell the
 * game's music driver from its sound-effect routines. */
#ifndef SNDROUTE_H
#define SNDROUTE_H
#include <stdint.h>
#include "sid.h"
#include "opl.h"

enum { DEV_ORIGINAL = 0, DEV_FM = 1, DEV_MIDI = 2, DEV_DIGI = 3, DEV_OFF = 4 };

typedef void (*midi_out_fn)(void *user, uint8_t status, uint8_t d1, uint8_t d2);

typedef struct {
    uint8_t reg[32];
    uint8_t touched;              /* voices this view has written */
} sid_view;

typedef struct {
    int note, chan, prog, on;
    double base_hz;
} midi_voice;

typedef struct {
    int music_dev, sfx_dev;
    int is_apple;
    /* writer-PC classification ranges (C64) */
    uint16_t music_lo, music_hi, sfx_lo, sfx_hi;
    sid_view view[2];             /* 0 music, 1 sfx */
    sid_chip sid_music, sid_sfx;  /* per-class SID renderers when split */
    opl_chip opl;
    uint8_t opl_wave[2][3];       /* current patch per voice (to avoid rewriting) */
    int8_t opl_gate[2][3];
    midi_voice mv[3];
    midi_out_fn midi; void *midi_user;
    double cpu_hz, rate;
    float *mix; int mix_cap, mix_len;
    /* apple speaker analysis */
    uint32_t spk_t[2048]; int n_spk; uint64_t spk_last;
    int a2_note_on; double a2_hz; int a2_midi_note, a2_midi_prog, a2_hit_frames;
    int digi_hold; float digi_last;
    float master;
} sndroute;

void snd_init(sndroute *s, int is_apple, double cpu_hz, double rate);
void snd_set_devices(sndroute *s, int music_dev, int sfx_dev);
void snd_set_classifier(sndroute *s, uint16_t music_lo, uint16_t music_hi, uint16_t sfx_lo, uint16_t sfx_hi);
/* C64: called for every SID write (from the machine hook) */
void snd_sid_write(sndroute *s, int reg, uint8_t v, uint16_t pc);
/* advance renderers that are clocked by CPU cycles (call with the machine's cycles per frame) */
void snd_clock(sndroute *s, int cycles);
/* Apple: speaker toggle at absolute cycle */
void snd_speaker(sndroute *s, uint64_t cycle);
void snd_apple_frame(sndroute *s, uint64_t frame_start, int frame_cycles);
void snd_apple_event(sndroute *s, int x, int y);   /* game's start-sound routine */
void snd_apple_step(sndroute *s, int v);           /* one step of the game's pitch sweep (0 = end) */
/* mix: original = machine's own output (SID or speaker). Output n samples into s->mix */
void snd_mix(sndroute *s, const float *original, int n);
void snd_all_notes_off(sndroute *s);
#endif
