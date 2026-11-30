#ifndef ABC_MIDI_H
#define ABC_MIDI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Standard MIDI File reader.  All tracks are merged into one list in time
   order (ties keep track order, then file order) and tick times are turned
   into microseconds through the tempo map. */

typedef struct MidiEvent {
    uint64_t time_us;
    uint32_t tick;
    uint8_t status;   /* channel message status byte (0x80-0xEF) */
    uint8_t data1, data2;
} MidiEvent;

typedef struct MidiSong {
    MidiEvent *events;
    int count;
    uint64_t length_us;   /* time of the last end-of-track */
    int format, tracks, division;
} MidiSong;

/* Parse `data`.  On failure returns false and writes a reason to `err`. */
bool midi_parse(const unsigned char *data, size_t len, MidiSong *out, char *err, size_t errlen);
bool midi_load_file(const char *path, MidiSong *out, char *err, size_t errlen);
void midi_free(MidiSong *song);

#endif
