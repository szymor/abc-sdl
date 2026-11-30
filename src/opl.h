#ifndef ABC_OPL_H
#define ABC_OPL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* C interface to the vendored ymfm YMF262 (OPL3) emulator. */
typedef struct Opl Opl;

/* The chip runs from the standard 14.31818 MHz clock; its native output
   rate is clock / 288 = 49716 Hz.  Callers resample if needed. */
#define OPL_CLOCK 14318180u
#define OPL_RATE 49716

Opl *opl_create(void);
void opl_destroy(Opl *o);
void opl_reset(Opl *o);
/* Register write; bank 0 = registers 0x000-0x0FF, bank 1 = 0x100-0x1FF. */
void opl_write(Opl *o, int bank, uint8_t reg, uint8_t value);
/* Render `frames` stereo frames (interleaved L, R) at OPL_RATE. */
void opl_generate(Opl *o, int16_t *out, int frames);

#ifdef __cplusplus
}
#endif

#endif
