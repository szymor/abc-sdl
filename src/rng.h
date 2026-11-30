#ifndef ABC_RNG_H
#define ABC_RNG_H

#include <stdint.h>

/* Port rule: the random source of the port (today only the music playlist
   uses it).  Not the original's generator: Delphi's System.Random constant
   ($08088405) does not occur in ABC.EXE, so how TRandomMediaPlayer picks a
   track is still to be traced (REPAIR_PLAN R3).  xorshift32; seeded from
   the clock in play, with a fixed seed in scripts so runs repeat exactly. */
void rng_seed(uint32_t seed);
/* Uniform integer in [0, n), n > 0. */
uint32_t rng_below(uint32_t n);

#endif
