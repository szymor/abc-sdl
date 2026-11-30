#include "wav.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Layout (Microsoft "Multimedia Programming Interface and Data
   Specifications 1.0"): "RIFF" u32 size "WAVE", then chunks of 4-byte id +
   u32 size + data, padded to an even length.  "fmt " holds u16 format tag
   (1 = PCM), u16 channels, u32 rate, u32 bytes/s, u16 block align, u16 bits.
   The disc's files also carry "fact", "LIST" and "smpl" chunks, which are
   skipped. */

static void fail(char *err, size_t errlen, const char *fmt, ...)
{
    if (!err || !errlen)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static unsigned u16(const uint8_t *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

bool wav_parse(const uint8_t *d, size_t len, WavInfo *out, char *err, size_t errlen)
{
    memset(out, 0, sizeof(*out));
    if (len < 12 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) {
        fail(err, errlen, "not a RIFF WAVE file");
        return false;
    }
    uint32_t riff = u32(d + 4);
    if (riff < 4 || riff > len - 8) {
        fail(err, errlen, "RIFF size %u does not fit the %zu-byte buffer", riff, len);
        return false;
    }
    size_t end = 8 + (size_t)riff;
    size_t i = 12;
    bool have_fmt = false;
    while (end - i >= 8) {
        const uint8_t *c = d + i;
        uint32_t size = u32(c + 4);
        if (size > end - i - 8) {
            fail(err, errlen, "chunk %.4s (%u bytes) runs past the RIFF end", (const char *)c, size);
            return false;
        }
        if (memcmp(c, "fmt ", 4) == 0) {
            if (size < 16) {
                fail(err, errlen, "fmt chunk too short (%u bytes)", size);
                return false;
            }
            unsigned tag = u16(c + 8);
            out->channels = (int)u16(c + 10);
            out->rate = (int)u32(c + 12);
            out->bits = (int)u16(c + 22);
            if (tag != 1 || out->channels < 1 || out->channels > 2 ||
                (out->bits != 8 && out->bits != 16) || out->rate < 4000 || out->rate > 96000) {
                fail(err, errlen, "unsupported WAVE format: tag %u, %d ch, %d Hz, %d bit",
                     tag, out->channels, out->rate, out->bits);
                return false;
            }
            have_fmt = true;
        } else if (memcmp(c, "data", 4) == 0) {
            if (!have_fmt) {
                fail(err, errlen, "data chunk before fmt chunk");
                return false;
            }
            out->data_offset = i + 8;
            out->data_len = size;
            return true;
        }
        i += 8 + (size_t)size;
        if (size & 1)
            i += i < end;   /* pad byte, if the RIFF size includes it */
    }
    fail(err, errlen, have_fmt ? "no data chunk" : "no fmt chunk");
    return false;
}
