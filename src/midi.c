#include "midi.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* Layout: Standard MIDI Files 1.0 (MIDI Manufacturers Association).
   "MThd" u32 6, u16 format, u16 ntrks, u16 division; then ntrks "MTrk"
   chunks of <delta-time VLQ> <event>, with running status for channel
   messages, F0/F7 sysex and FF meta events (FF 51 = tempo, FF 2F = end). */

typedef struct {
    uint32_t tick;
    int track, seq;
    bool tempo;          /* FF 51: data holds microseconds per quarter */
    bool end;            /* FF 2F */
    uint32_t tempo_us;
    uint8_t status, d1, d2;
} RawEvent;

static void fail(char *err, size_t errlen, const char *fmt, ...)
{
    if (!err || !errlen)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

static uint32_t be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static bool vlq(const unsigned char *p, size_t end, size_t *i, uint32_t *v)
{
    uint32_t r = 0;
    for (int n = 0; n < 4; n++) {
        if (*i >= end)
            return false;
        unsigned char c = p[(*i)++];
        r = (r << 7) | (c & 0x7F);
        if (!(c & 0x80)) {
            *v = r;
            return true;
        }
    }
    return false;
}

static int cmp_raw(const void *a, const void *b)
{
    const RawEvent *x = a, *y = b;
    if (x->tick != y->tick)
        return x->tick < y->tick ? -1 : 1;
    if (x->track != y->track)
        return x->track - y->track;
    return x->seq - y->seq;
}

bool midi_parse(const unsigned char *d, size_t len, MidiSong *out, char *err, size_t errlen)
{
    memset(out, 0, sizeof(*out));
    if (len < 14 || memcmp(d, "MThd", 4) != 0 || be32(d + 4) < 6) {
        fail(err, errlen, "not a MIDI file (no MThd header)");
        return false;
    }
    int format = (d[8] << 8) | d[9];
    int ntrks = (d[10] << 8) | d[11];
    int division = (d[12] << 8) | d[13];
    if (format > 2 || ntrks < 1) {
        fail(err, errlen, "unsupported MIDI format %d with %d tracks", format, ntrks);
        return false;
    }
    if (format == 2) {
        fail(err, errlen, "MIDI format 2 (independent songs) is not supported");
        return false;
    }
    if (division == 0) {
        fail(err, errlen, "MIDI division is zero");
        return false;
    }
    size_t pos = 8 + be32(d + 4);
    RawEvent *raw = NULL;
    int nraw = 0, cap = 0;
    for (int t = 0; t < ntrks; t++) {
        if (pos > len || len - pos < 8 || memcmp(d + pos, "MTrk", 4) != 0) {
            fail(err, errlen, "track %d: missing MTrk chunk at offset %zu", t, pos);
            goto bad;
        }
        uint32_t tlen = be32(d + pos + 4);
        size_t i = pos + 8;
        if (tlen > len - i) {
            fail(err, errlen, "track %d: chunk length %u runs past the end of the file", t, tlen);
            goto bad;
        }
        size_t end = i + tlen;
        uint32_t tick = 0;
        uint8_t running = 0;
        int seq = 0;
        bool ended = false;
        while (i < end && !ended) {
            uint32_t delta;
            if (!vlq(d, end, &i, &delta) || i >= end) {
                fail(err, errlen, "track %d: truncated delta time at offset %zu", t, i);
                goto bad;
            }
            tick += delta;
            RawEvent ev = {.tick = tick, .track = t, .seq = seq++};
            uint8_t b = d[i];
            if (b == 0xFF) {
                if (end - i < 2) {
                    fail(err, errlen, "track %d: truncated meta event", t);
                    goto bad;
                }
                uint8_t type = d[i + 1];
                i += 2;
                uint32_t mlen;
                if (!vlq(d, end, &i, &mlen) || mlen > end - i) {
                    fail(err, errlen, "track %d: meta event %02X runs past the track", t, type);
                    goto bad;
                }
                if (type == 0x51 && mlen == 3) {
                    ev.tempo = true;
                    ev.tempo_us = ((uint32_t)d[i] << 16) | ((uint32_t)d[i + 1] << 8) | d[i + 2];
                } else if (type == 0x2F) {
                    ev.end = true;
                    ended = true;
                }
                i += mlen;
                if (!ev.tempo && !ev.end)
                    continue;
            } else if (b == 0xF0 || b == 0xF7) {
                i++;
                uint32_t slen;
                if (!vlq(d, end, &i, &slen) || slen > end - i) {
                    fail(err, errlen, "track %d: sysex runs past the track", t);
                    goto bad;
                }
                i += slen;
                running = 0; /* sysex cancels running status */
                continue;
            } else {
                if (b & 0x80) {
                    if (b >= 0xF0) {
                        fail(err, errlen, "track %d: unexpected status %02X at offset %zu", t, b, i);
                        goto bad;
                    }
                    running = b;
                    i++;
                } else if (!running) {
                    fail(err, errlen, "track %d: data byte without running status at offset %zu", t, i);
                    goto bad;
                }
                int n = ((running & 0xF0) == 0xC0 || (running & 0xF0) == 0xD0) ? 1 : 2;
                if (end - i < (size_t)n) {
                    fail(err, errlen, "track %d: truncated channel message", t);
                    goto bad;
                }
                ev.status = running;
                ev.d1 = d[i] & 0x7F;
                ev.d2 = n == 2 ? (d[i + 1] & 0x7F) : 0;
                i += (size_t)n;
            }
            if (nraw == cap) {
                cap = cap ? cap * 2 : 256;
                raw = xrealloc(raw, (size_t)cap * sizeof(*raw));
            }
            raw[nraw++] = ev;
        }
        if (!ended) {
            fail(err, errlen, "track %d: no end-of-track event", t);
            goto bad;
        }
        pos = end;
    }
    qsort(raw, (size_t)nraw, sizeof(*raw), cmp_raw);

    /* Tick -> microseconds.  Division with the top bit set is SMPTE:
       -frames_per_second in the high byte, ticks per frame in the low. */
    double us_per_tick;
    bool smpte = (division & 0x8000) != 0;
    if (smpte) {
        int fps = 256 - (division >> 8);
        int tpf = division & 0xFF;
        if (fps <= 0 || tpf <= 0) {
            fail(err, errlen, "bad SMPTE division %04X", division);
            goto bad;
        }
        us_per_tick = 1e6 / ((double)fps * tpf);
    } else {
        us_per_tick = 500000.0 / division; /* default tempo 120 BPM */
    }
    out->events = xmalloc(sizeof(MidiEvent) * (size_t)(nraw ? nraw : 1));
    double now = 0.0;
    uint32_t last_tick = 0;
    for (int k = 0; k < nraw; k++) {
        now += (double)(raw[k].tick - last_tick) * us_per_tick;
        last_tick = raw[k].tick;
        if (raw[k].tempo) {
            if (!smpte && raw[k].tempo_us > 0)
                us_per_tick = (double)raw[k].tempo_us / division;
            continue;
        }
        if (raw[k].end) {
            uint64_t t = (uint64_t)(now + 0.5);
            if (t > out->length_us)
                out->length_us = t;
            continue;
        }
        MidiEvent *e = &out->events[out->count++];
        e->time_us = (uint64_t)(now + 0.5);
        e->tick = raw[k].tick;
        e->status = raw[k].status;
        e->data1 = raw[k].d1;
        e->data2 = raw[k].d2;
    }
    free(raw);
    out->format = format;
    out->tracks = ntrks;
    out->division = division;
    return true;
bad:
    free(raw);
    midi_free(out);
    return false;
}

bool midi_load_file(const char *path, MidiSong *out, char *err, size_t errlen)
{
    size_t len = 0;
    unsigned char *buf = read_file(path, &len);
    if (!buf) {
        memset(out, 0, sizeof(*out));
        fail(err, errlen, "cannot read %s", path);
        return false;
    }
    bool ok = midi_parse(buf, len, out, err, errlen);
    free(buf);
    return ok;
}

void midi_free(MidiSong *song)
{
    free(song->events);
    memset(song, 0, sizeof(*song));
}
