#ifndef ABC_WAV_H
#define ABC_WAV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* RIFF WAVE header check for the disc's sounds (loose WAV/ files and the
   ones embedded in scene files).  Only PCM occurs: 8/16-bit, mono/stereo,
   22050/44100 Hz.  The samples themselves are decoded by SDL_mixer. */

typedef struct WavInfo {
    int channels, rate, bits;
    size_t data_offset, data_len;   /* PCM bytes inside the buffer */
} WavInfo;

/* Walk the chunks: "RIFF" size must fit the buffer, a PCM "fmt " chunk must
   come before "data", and "data" must lie inside the RIFF size. */
bool wav_parse(const uint8_t *d, size_t len, WavInfo *out, char *err, size_t errlen);

#endif
