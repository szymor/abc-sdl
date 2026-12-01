#ifndef ABC_AVCLOCK_H
#define ABC_AVCLOCK_H

#include <stdbool.h>
#include <stdint.h>

/* Playback clock of one video clip (REPAIR_PLAN R4, PORTING_GUIDELINES
   rule 8: the audio clock is master).

   While the soundtrack plays, clip time is the audio actually heard: the
   track's mixed position minus the output latency, moved on by the game
   clock between the mixer's buffer-sized steps (never more than one
   latency, so it cannot run ahead of the sound).  Once the soundtrack has
   drained, or for a silent clip, clip time continues on the game clock from
   where the audio left it.  Pause freezes it.  Clip time never goes back.

   Pure arithmetic, no SDL: unit-tested by `abc-tool unit`. */
typedef struct {
    bool follow_audio;      /* still taking time from the soundtrack */
    bool paused;
    double base_ms;         /* clip time at base_wall (game clock path) */
    uint64_t base_wall;
    int64_t last_pos;       /* last mixed position seen, ms */
    uint64_t last_pos_wall; /* game clock when it last changed */
    double last_t;          /* last clip time returned */
} AvClock;

void avclock_start(AvClock *c, uint64_t now, bool has_audio);

/* Clip time in ms at game time `now`.  `audio_pos_ms` is the soundtrack's
   mixed position, or a negative value once it has stopped (or never
   existed); `latency_ms` is the output latency to subtract. */
double avclock_time(AvClock *c, uint64_t now, int64_t audio_pos_ms, int latency_ms);

void avclock_pause(AvClock *c, uint64_t now);
void avclock_resume(AvClock *c, uint64_t now);

#endif
