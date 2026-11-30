#ifndef ABC_FMSYNTH_H
#define ABC_FMSYNTH_H

#include <stdbool.h>
#include <stdint.h>

#include "midi.h"

/* General MIDI on an OPL3: GENMIDI (DMX "#OPL_II#") patches, 18 two-operator
   channels, oldest-voice stealing.  Plus a song player that feeds it from a
   MidiSong.  Not thread-safe: the caller serialises access. */

typedef struct FmSynth FmSynth;

/* `bank` is a GENMIDI lump; NULL uses the built-in Freedoom bank. */
FmSynth *fmsynth_create(const unsigned char *bank, int bank_len);
void fmsynth_destroy(FmSynth *s);

/* Channel message (status 0x80-0xEF). */
void fmsynth_event(FmSynth *s, uint8_t status, uint8_t d1, uint8_t d2);
/* Silence every voice and reset controllers. */
void fmsynth_reset(FmSynth *s);

/* Start playing `song` (taken over; freed by the synth) from the start. */
void fmsynth_play(FmSynth *s, MidiSong *song);
void fmsynth_stop(FmSynth *s);
bool fmsynth_playing(const FmSynth *s);   /* false once the song has ended */
/* Render `frames` stereo frames at OPL_RATE, advancing the song. */
void fmsynth_render(FmSynth *s, int16_t *out, int frames);
/* Release held notes without moving the song position (used on pause). */
void fmsynth_all_notes_off(FmSynth *s);

#endif
