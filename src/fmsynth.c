#include "fmsynth.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "opl.h"
#include "util.h"
#include "genmidi_freedoom.h"

/* GENMIDI ("#OPL_II#", the DMX sound library's bank format):
     8-byte header, 175 instruments of 36 bytes, then 175 names of 32 bytes.
   Instrument: u16 flags (1 = fixed pitch, 4 = two voices), u8 fine tune of
   the second voice (128 = none), u8 fixed note, then two 16-byte voices:
     modulator 0x20, 0x60, 0x80, 0xE0 values, modulator KSL (0x40 high bits),
     modulator level (0x40 low bits), feedback/connection (0xC0), carrier
     0x20, 0x60, 0x80, 0xE0, KSL, level, unused, s16 note offset.
   Instruments 0-127 are the General MIDI programs, 128-174 the percussion
   keys 35-81 of MIDI channel 10. */
#define GM_INSTRUMENTS 175
#define GM_INSTR_SIZE 36
#define GM_PERC_FIRST 35
#define GM_PERC_LAST 81

#define OPL_CHANNELS 18
#define MIDI_CHANNELS 16
#define PERC_CHANNEL 9
#define BEND_RANGE 2.0   /* semitones, the General MIDI default */

typedef struct {
    uint8_t mod[6], feedback, car[6];
    int note_offset;
} GmVoice;

typedef struct {
    int flags, fine_tune, fixed_note;
    GmVoice voice[2];
} GmInstrument;

typedef struct {
    bool used, keyon;
    int midi_ch, key, note, which;
    const GmInstrument *instr;
    int velocity;
    uint32_t age;
} Voice;

typedef struct {
    int program, volume, expression, pan, bend;
} Channel;

struct FmSynth {
    Opl *opl;
    GmInstrument instr[GM_INSTRUMENTS];
    Voice voice[OPL_CHANNELS];
    Channel ch[MIDI_CHANNELS];
    uint32_t clock;

    MidiSong song;
    bool has_song, playing;
    int next;
    uint64_t frame;
};

/* Operator offsets of the nine 2-op channels in each OPL register bank. */
static const uint8_t kOpOffset[9] = {0x00, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x10, 0x11, 0x12};

static void wr(FmSynth *s, int c, uint8_t base, uint8_t value)
{
    opl_write(s->opl, c / 9, (uint8_t)(base + (c % 9)), value);
}

static void wr_op(FmSynth *s, int c, bool carrier, uint8_t base, uint8_t value)
{
    uint8_t off = (uint8_t)(kOpOffset[c % 9] + (carrier ? 3 : 0));
    opl_write(s->opl, c / 9, (uint8_t)(base + off), value);
}

static bool parse_bank(FmSynth *s, const unsigned char *b, int len)
{
    if (len < 8 + GM_INSTRUMENTS * GM_INSTR_SIZE || memcmp(b, "#OPL_II#", 8) != 0)
        return false;
    for (int i = 0; i < GM_INSTRUMENTS; i++) {
        const unsigned char *p = b + 8 + i * GM_INSTR_SIZE;
        GmInstrument *in = &s->instr[i];
        in->flags = p[0] | (p[1] << 8);
        in->fine_tune = p[2];
        in->fixed_note = p[3];
        for (int v = 0; v < 2; v++) {
            const unsigned char *q = p + 4 + v * 16;
            GmVoice *gv = &in->voice[v];
            memcpy(gv->mod, q, 6);
            gv->feedback = q[6];
            memcpy(gv->car, q + 7, 6);
            gv->note_offset = (int16_t)(q[14] | (q[15] << 8));
        }
    }
    return true;
}

static void reset_channels(FmSynth *s)
{
    for (int c = 0; c < MIDI_CHANNELS; c++)
        s->ch[c] = (Channel){.program = 0, .volume = 100, .expression = 127, .pan = 64, .bend = 0};
}

FmSynth *fmsynth_create(const unsigned char *bank, int bank_len)
{
    FmSynth *s = xcalloc(1, sizeof(*s));
    if (!bank) {
        bank = genmidi_freedoom;
        bank_len = (int)sizeof(genmidi_freedoom);
    }
    if (!parse_bank(s, bank, bank_len)) {
        log_warn("music: bad GENMIDI instrument bank");
        free(s);
        return NULL;
    }
    s->opl = opl_create();
    if (!s->opl) {
        free(s);
        return NULL;
    }
    reset_channels(s);
    return s;
}

void fmsynth_destroy(FmSynth *s)
{
    if (!s)
        return;
    if (s->has_song)
        midi_free(&s->song);
    opl_destroy(s->opl);
    free(s);
}

/* Attenuation in OPL level steps (0.75 dB) for a gain of (v/127)^2 per
   factor: the usual General MIDI volume and velocity curve, 40*log10(v/127)
   dB each. */
static int curve_steps(int v)
{
    if (v <= 0)
        return 64;
    double db = 40.0 * log10((double)v / 127.0);
    return (int)lround(-db / 0.75);
}

static uint8_t level(uint8_t ksl_level_base, uint8_t level_bits, int extra)
{
    int l = (level_bits & 0x3F) + extra;
    if (l > 0x3F)
        l = 0x3F;
    return (uint8_t)((ksl_level_base & 0xC0) | l);
}

static void set_levels(FmSynth *s, int c)
{
    Voice *v = &s->voice[c];
    const GmVoice *gv = &v->instr->voice[v->which];
    const Channel *ch = &s->ch[v->midi_ch];
    int extra = curve_steps(v->velocity) + curve_steps(ch->volume) + curve_steps(ch->expression);
    wr_op(s, c, true, 0x40, level(gv->car[4], gv->car[5], extra));
    /* In additive mode (connection bit set) the modulator is heard too. */
    bool additive = gv->feedback & 1;
    wr_op(s, c, false, 0x40, level(gv->mod[4], gv->mod[5], additive ? extra : 0));
}

static uint8_t pan_bits(int pan)
{
    /* OPL3 can only route a channel left (bit 4), right (bit 5) or both. */
    if (pan <= 32)
        return 0x10;
    if (pan >= 96)
        return 0x20;
    return 0x30;
}

static void set_frequency(FmSynth *s, int c)
{
    Voice *v = &s->voice[c];
    const GmVoice *gv = &v->instr->voice[v->which];
    double semis = (double)v->note + gv->note_offset +
                   (double)s->ch[v->midi_ch].bend / 8192.0 * BEND_RANGE;
    if (v->which == 1)
        semis += (double)(v->instr->fine_tune - 128) / 64.0;
    double freq = 440.0 * pow(2.0, (semis - 69.0) / 12.0);
    double rate = (double)OPL_CLOCK / 288.0;
    int block = 0;
    double fnum = freq * (double)(1 << 20) / rate;
    while (fnum >= 1024.0 && block < 7) {
        block++;
        fnum /= 2.0;
    }
    int f = (int)lround(fnum);
    if (f > 1023)
        f = 1023;
    if (f < 0)
        f = 0;
    wr(s, c, 0xA0, (uint8_t)(f & 0xFF));
    wr(s, c, 0xB0, (uint8_t)((v->keyon ? 0x20 : 0) | (block << 2) | (f >> 8)));
}

static void key_off(FmSynth *s, int c)
{
    Voice *v = &s->voice[c];
    if (!v->used)
        return;
    v->keyon = false;
    set_frequency(s, c);
}

static int alloc_voice(FmSynth *s)
{
    int best = -1;
    for (int c = 0; c < OPL_CHANNELS; c++)
        if (!s->voice[c].used)
            return c;
    /* Prefer a released voice, then the oldest held one. */
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (int c = 0; c < OPL_CHANNELS; c++) {
            Voice *v = &s->voice[c];
            if (pass == 0 && v->keyon)
                continue;
            if (best < 0 || v->age < s->voice[best].age)
                best = c;
        }
    /* Silence the stolen voice at once (fast release, key off). */
    wr_op(s, best, false, 0x80, 0xFF);
    wr_op(s, best, true, 0x80, 0xFF);
    s->voice[best].keyon = false;
    set_frequency(s, best);
    return best;
}

static void start_voice(FmSynth *s, int midi_ch, int key, int note, int vel,
                        const GmInstrument *in, int which)
{
    int c = alloc_voice(s);
    Voice *v = &s->voice[c];
    const GmVoice *gv = &in->voice[which];
    *v = (Voice){.used = true, .keyon = true, .midi_ch = midi_ch, .key = key, .note = note,
                 .which = which, .instr = in, .velocity = vel, .age = ++s->clock};
    wr_op(s, c, false, 0x20, gv->mod[0]);
    wr_op(s, c, false, 0x60, gv->mod[1]);
    wr_op(s, c, false, 0x80, gv->mod[2]);
    wr_op(s, c, false, 0xE0, gv->mod[3]);
    wr_op(s, c, true, 0x20, gv->car[0]);
    wr_op(s, c, true, 0x60, gv->car[1]);
    wr_op(s, c, true, 0x80, gv->car[2]);
    wr_op(s, c, true, 0xE0, gv->car[3]);
    wr(s, c, 0xC0, (uint8_t)((gv->feedback & 0x0F) | pan_bits(s->ch[midi_ch].pan)));
    set_levels(s, c);
    set_frequency(s, c);
}

static void note_off(FmSynth *s, int midi_ch, int key)
{
    for (int c = 0; c < OPL_CHANNELS; c++) {
        Voice *v = &s->voice[c];
        if (v->used && v->keyon && v->midi_ch == midi_ch && v->key == key)
            key_off(s, c);
    }
}

static void note_on(FmSynth *s, int midi_ch, int key, int vel)
{
    if (vel == 0) {
        note_off(s, midi_ch, key);
        return;
    }
    const GmInstrument *in;
    if (midi_ch == PERC_CHANNEL) {
        if (key < GM_PERC_FIRST || key > GM_PERC_LAST)
            return;
        in = &s->instr[128 + key - GM_PERC_FIRST];
    } else {
        in = &s->instr[s->ch[midi_ch].program & 0x7F];
    }
    note_off(s, midi_ch, key);   /* retrigger */
    int note = (in->flags & 1) ? in->fixed_note : key;
    start_voice(s, midi_ch, key, note, vel, in, 0);
    if (in->flags & 4)
        start_voice(s, midi_ch, key, note, vel, in, 1);
}

static void update_channel(FmSynth *s, int midi_ch, bool levels, bool freq, bool pan)
{
    for (int c = 0; c < OPL_CHANNELS; c++) {
        Voice *v = &s->voice[c];
        if (!v->used || v->midi_ch != midi_ch)
            continue;
        if (levels)
            set_levels(s, c);
        if (freq)
            set_frequency(s, c);
        if (pan) {
            const GmVoice *gv = &v->instr->voice[v->which];
            wr(s, c, 0xC0, (uint8_t)((gv->feedback & 0x0F) | pan_bits(s->ch[midi_ch].pan)));
        }
    }
}

void fmsynth_all_notes_off(FmSynth *s)
{
    for (int c = 0; c < OPL_CHANNELS; c++)
        key_off(s, c);
}

void fmsynth_event(FmSynth *s, uint8_t status, uint8_t d1, uint8_t d2)
{
    int mc = status & 0x0F;
    Channel *ch = &s->ch[mc];
    switch (status & 0xF0) {
    case 0x80:
        note_off(s, mc, d1);
        break;
    case 0x90:
        note_on(s, mc, d1, d2);
        break;
    case 0xB0:
        switch (d1) {
        case 7:
            ch->volume = d2;
            update_channel(s, mc, true, false, false);
            break;
        case 10:
            ch->pan = d2;
            update_channel(s, mc, false, false, true);
            break;
        case 11:
            ch->expression = d2;
            update_channel(s, mc, true, false, false);
            break;
        case 120: /* all sound off */
        case 123: /* all notes off */
            for (int c = 0; c < OPL_CHANNELS; c++)
                if (s->voice[c].used && s->voice[c].midi_ch == mc)
                    key_off(s, c);
            break;
        case 121: /* reset controllers */
            ch->volume = 100;
            ch->expression = 127;
            ch->pan = 64;
            ch->bend = 0;
            update_channel(s, mc, true, true, true);
            break;
        default:
            break;
        }
        break;
    case 0xC0:
        ch->program = d1;
        break;
    case 0xE0:
        ch->bend = ((d2 << 7) | d1) - 8192;
        update_channel(s, mc, false, true, false);
        break;
    default:
        break; /* aftertouch: ignored */
    }
}

void fmsynth_reset(FmSynth *s)
{
    opl_reset(s->opl);
    memset(s->voice, 0, sizeof(s->voice));
    reset_channels(s);
}

void fmsynth_play(FmSynth *s, MidiSong *song)
{
    fmsynth_stop(s);
    s->song = *song;
    memset(song, 0, sizeof(*song));
    s->has_song = true;
    s->playing = true;
    s->next = 0;
    s->frame = 0;
}

void fmsynth_stop(FmSynth *s)
{
    if (s->has_song)
        midi_free(&s->song);
    s->has_song = false;
    s->playing = false;
    fmsynth_reset(s);
}

bool fmsynth_playing(const FmSynth *s)
{
    return s->playing;
}

static uint64_t us_to_frame(uint64_t us)
{
    return (us * (uint64_t)OPL_CLOCK) / (288ull * 1000000ull);
}

void fmsynth_render(FmSynth *s, int16_t *out, int frames)
{
    while (frames > 0) {
        int n = frames;
        if (s->playing) {
            while (s->next < s->song.count &&
                   us_to_frame(s->song.events[s->next].time_us) <= s->frame) {
                const MidiEvent *e = &s->song.events[s->next++];
                fmsynth_event(s, e->status, e->data1, e->data2);
            }
            uint64_t until = s->next < s->song.count
                                 ? us_to_frame(s->song.events[s->next].time_us)
                                 : us_to_frame(s->song.length_us);
            if (s->next >= s->song.count && s->frame >= until) {
                s->playing = false;
                fmsynth_all_notes_off(s);
            } else if (until > s->frame && until - s->frame < (uint64_t)n) {
                n = (int)(until - s->frame);
            }
        }
        opl_generate(s->opl, out, n);
        out += 2 * n;
        frames -= n;
        s->frame += (uint64_t)n;
    }
}
