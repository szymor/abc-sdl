#ifndef ABC_CLOCK_H
#define ABC_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

/* The game's clock in milliseconds.  Normally SDL_GetTicks(); scripts
   (--script) switch to a virtual clock that only moves when a `wait`
   command advances it, so test runs neither sleep nor depend on machine
   speed.  Every engine timer (animations, cue delays, toasts, video frames)
   reads this, never SDL_GetTicks() directly. */
uint64_t clock_ms(void);

/* Switch to the virtual clock, starting at `start_ms` (non-zero: some
   timers use 0 for "not set"). */
void clock_use_virtual(uint64_t start_ms);
bool clock_is_virtual(void);
void clock_advance(uint64_t ms);

#endif
