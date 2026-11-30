/* libFuzzer targets for the format readers in abc_core (REPAIR_PLAN R7).
   Built once per reader with -DFUZZ_<NAME>; see tools/check and the
   ABC_FUZZ option in CMakeLists.txt.  Each target must reject or accept any
   input without crashing, reading out of bounds or leaking. */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bmp.h"
#include "dfm.h"
#include "midi.h"
#include "ne.h"
#include "wav.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char err[256];
#if defined(FUZZ_DFM)
    int n = 0;
    DfmComponent **recs = dfm_parse_checked(data, size, &n, err, sizeof(err));
    dfm_free(recs, n);
#elif defined(FUZZ_BMP)
    const uint8_t *p = data;
    size_t len = size;
    BmpImage img;
    /* Both the DFM blob wrappers and bare BMP files. */
    if (!bmp_unwrap(data, size, &p, &len, err, sizeof(err))) {
        p = data;
        len = size;
    }
    if (bmp_decode(p, len, &img, err, sizeof(err)))
        bmp_free(&img);
#elif defined(FUZZ_WAV)
    WavInfo w;
    if (wav_parse(data, size, &w, err, sizeof(err)) &&
        (w.data_offset > size || w.data_len > size - w.data_offset))
        abort();   /* a reported data range must lie inside the buffer */
#elif defined(FUZZ_MIDI)
    MidiSong song;
    if (midi_parse(data, size, &song, err, sizeof(err)))
        midi_free(&song);
#elif defined(FUZZ_NE)
    NeCursor c;
    const unsigned char *res;
    size_t rlen;
    ne_load_cursor(data, size, "PEDZEL", &c);
    if (ne_find_resource(data, size, NE_RT_CURSOR, "#1", &res, &rlen) &&
        (res < data || rlen > size - (size_t)(res - data)))
        abort();
#else
#error "define one FUZZ_* target"
#endif
    (void)err;
    return 0;
}
