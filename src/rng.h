#ifndef ABC_RNG_H
#define ABC_RNG_H

#include <stdint.h>

/* Delphi 1 System.Random as ABC.EXE has it (traced, 1058:3485/3428/34bd):
   RandSeed := RandSeed * $08088405 + 1, Random(n) = (RandSeed * n) shr 32;
   Randomize seeds RandSeed from the DOS time (INT 21h AH=2Ch): low word
   hours:minutes (CX), high word seconds:hundredths (DX).
   TRandomMediaPlayer calls Randomize before every pick (1010:0350). */
void rng_seed(uint32_t seed);
/* Randomize from a time of day. */
void rng_randomize(int hours, int minutes, int seconds, int hundredths);
/* Random(n): uniform integer in [0, n), n > 0. */
uint32_t rng_below(uint32_t n);

#endif
