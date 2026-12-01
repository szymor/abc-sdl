/* abc-tool: headless inspection and self-test of the disc formats, built on
   abc_core only (no SDL).  DATA may be the extracted folder or the CD image
   itself (.iso, .mdf, .bin).  Its dumps are compared with the Python RE tools
   by tools/check_formats.py.

     abc-tool dump-scene FILE.FRM      canonical DFM dump
     abc-tool dump-bmp FILE.FRM        every embedded bitmap: size, depth,
                                       palette and pixel checksums
     abc-tool dump-wav FILE.FRM|.WAV   every embedded or loose WAV header
     abc-tool dump-cursor ABC.EXE NAME cursor size, hotspot and bit masks
     abc-tool dump-midi FILE.MID       merged MIDI event list
     abc-tool render-midi FILE.MID OUT.WAV
                                       play a MIDI file through the OPL3
                                       synth into a WAV file
     abc-tool self-test DATA           parse everything on the disc (folder
                                       or CD image), then
                                       check that truncated copies fail
                                       cleanly */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "avclock.h"
#include "bmp.h"
#include "dfm.h"
#include "fmsynth.h"
#include "midi.h"
#include "ne.h"
#include "opl.h"
#include "util.h"
#include "wav.h"

/* ---------- canonical DFM dump ----------
   One line per object and property, two spaces of indent per level:
     record N
     object CLASS NAME
       PROP = VALUE
   VALUE: int N | float %.17g | str "BYTES" | true | false | null
        | list [V, V] | set [IDENT, IDENT] | bin LEN CRC32
   Text bytes outside 0x20-0x7E, and '"' and '\', are written as \xNN. */

static void put_bytes(const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0x20 && c <= 0x7E && c != '"' && c != '\\')
            putchar(c);
        else
            printf("\\x%02x", c);
    }
}

static void put_value(const DfmValue *v)
{
    switch (v->type) {
    case DFM_NULL:
        fputs("null", stdout);
        break;
    case DFM_INT:
        printf("int %lld", v->i);
        break;
    case DFM_FLOAT:
        printf("float %.17g", v->f);
        break;
    case DFM_STR:
        fputs("str \"", stdout);
        put_bytes(v->s, v->s_len);
        putchar('"');
        break;
    case DFM_BOOL:
        fputs(v->i ? "true" : "false", stdout);
        break;
    case DFM_BIN:
        printf("bin %d %08x", v->bin_len, crc32_update(0, v->bin, (size_t)v->bin_len));
        break;
    case DFM_LIST:
    case DFM_SET:
        fputs(v->type == DFM_SET ? "set [" : "list [", stdout);
        for (int i = 0; i < v->count; i++) {
            if (i)
                fputs(", ", stdout);
            if (v->type == DFM_SET)
                put_bytes(v->items[i].s, v->items[i].s_len);
            else
                put_value(&v->items[i]);
        }
        putchar(']');
        break;
    }
}

static void put_component(const DfmComponent *c, int depth)
{
    printf("%*sobject ", depth * 2, "");
    put_bytes(c->cls, (int)strlen(c->cls));
    putchar(' ');
    put_bytes(c->name, (int)strlen(c->name));
    putchar('\n');
    for (int i = 0; i < c->nprops; i++) {
        printf("%*s", depth * 2 + 2, "");
        put_bytes(c->props[i].name, (int)strlen(c->props[i].name));
        fputs(" = ", stdout);
        put_value(&c->props[i].v);
        putchar('\n');
    }
    for (int i = 0; i < c->nchildren; i++)
        put_component(c->children[i], depth + 1);
}

static DfmComponent **load_scene(const char *path, int *n)
{
    size_t len = 0;
    unsigned char *buf = read_file(path, &len);
    if (!buf) {
        fprintf(stderr, "%s: cannot read\n", path);
        return NULL;
    }
    char err[256];
    DfmComponent **recs = dfm_parse_checked(buf, len, n, err, sizeof(err));
    free(buf);
    if (!recs)
        fprintf(stderr, "%s: %s\n", path, err);
    return recs;
}

static int cmd_dump_scene(const char *path)
{
    int n = 0;
    DfmComponent **recs = load_scene(path, &n);
    if (!recs)
        return 1;
    for (int i = 0; i < n; i++) {
        printf("record %d\n", i);
        put_component(recs[i], 0);
    }
    dfm_free(recs, n);
    return 0;
}

/* ---------- bitmaps ---------- */

typedef int (*BlobFn)(const char *where, const DfmValue *v, void *ctx);

static int walk_blobs(const DfmComponent *c, const char *rec, BlobFn fn, void *ctx)
{
    int rc = 0;
    for (int i = 0; i < c->nprops; i++)
        if (c->props[i].v.type == DFM_BIN) {
            char where[256];
            snprintf(where, sizeof(where), "%s/%s.%s", rec, c->name, c->props[i].name);
            rc |= fn(where, &c->props[i].v, ctx);
        }
    for (int i = 0; i < c->nchildren; i++)
        rc |= walk_blobs(c->children[i], rec, fn, ctx);
    return rc;
}

static bool is_bitmap_blob(const DfmValue *v)
{
    const unsigned char *b = v->bin;
    int n = v->bin_len;
    return (n >= 2 && b[0] == 'B' && b[1] == 'M') ||
           (n >= 12 && memcmp(b, "\x07TBitmap", 8) == 0) ||
           (n >= 6 && b[4] == 'B' && b[5] == 'M');
}

static int bmp_line(const char *where, const DfmValue *v, void *ctx)
{
    (void)ctx;
    if (!is_bitmap_blob(v))
        return 0;
    const uint8_t *p;
    size_t len;
    char err[160];
    BmpImage img;
    if (!bmp_unwrap(v->bin, (size_t)v->bin_len, &p, &len, err, sizeof(err)) ||
        !bmp_decode(p, len, &img, err, sizeof(err))) {
        printf("%s error %s\n", where, err);
        return 1;
    }
    uint32_t pix = img.indexed ? crc32_update(0, img.index, (size_t)img.w * img.h)
                               : crc32_update(0, img.rgb, (size_t)img.w * img.h * 3);
    uint32_t pal = img.indexed ? crc32_update(0, img.palette, (size_t)img.ncolors * 3) : 0;
    printf("%s %dx%d bpp %d colors %d pixels %08x palette %08x\n", where, img.w, img.h,
           img.bpp, img.indexed ? img.ncolors : 0, pix, pal);
    bmp_free(&img);
    return 0;
}

static int for_each_record_blob(const char *path, BlobFn fn, void *ctx)
{
    int n = 0;
    DfmComponent **recs = load_scene(path, &n);
    if (!recs)
        return 1;
    int rc = 0;
    for (int i = 0; i < n; i++) {
        char rec[32];
        snprintf(rec, sizeof(rec), "%d", i);
        rc |= walk_blobs(recs[i], rec, fn, ctx);
    }
    dfm_free(recs, n);
    return rc;
}

/* ---------- WAV ---------- */

static int wav_line(const char *where, const DfmValue *v, void *ctx)
{
    (void)ctx;
    if (v->bin_len < 4 || memcmp(v->bin, "RIFF", 4) != 0)
        return 0;
    WavInfo w;
    char err[160];
    if (!wav_parse(v->bin, (size_t)v->bin_len, &w, err, sizeof(err))) {
        printf("%s error %s\n", where, err);
        return 1;
    }
    printf("%s %d Hz %d ch %d bit data %zu @%zu crc %08x\n", where, w.rate, w.channels,
           w.bits, w.data_len, w.data_offset, crc32_update(0, v->bin + w.data_offset, w.data_len));
    return 0;
}

static int cmd_dump_wav(const char *path)
{
    if (str_iends(path, ".frm"))
        return for_each_record_blob(path, wav_line, NULL);
    size_t len = 0;
    unsigned char *buf = read_file(path, &len);
    if (!buf) {
        fprintf(stderr, "%s: cannot read\n", path);
        return 1;
    }
    DfmValue v = {.type = DFM_BIN, .bin = buf, .bin_len = (int)len};
    int rc = wav_line(path, &v, NULL);
    free(buf);
    return rc;
}

/* ---------- cursors and MIDI ---------- */

static int cmd_dump_cursor(const char *exe_path, const char *name)
{
    size_t len = 0;
    unsigned char *exe = read_file(exe_path, &len);
    if (!exe) {
        fprintf(stderr, "%s: cannot read\n", exe_path);
        return 1;
    }
    NeCursor c;
    bool ok = ne_load_cursor(exe, len, name, &c);
    free(exe);
    if (!ok)
        return 1;
    int bytes = (c.w + 7) / 8 * c.h;
    unsigned char *rgba = xmalloc((size_t)c.w * c.h * 4);
    int inverted = ne_cursor_rgba(&c, rgba);
    int black = 0, white = 0, clear = 0;
    for (int i = 0; i < c.w * c.h; i++) {
        if (!rgba[i * 4 + 3])
            clear++;
        else if (rgba[i * 4])
            white++;
        else
            black++;
    }
    free(rgba);
    printf("%s %dx%d hotspot %d,%d data %08x mask %08x black %d white %d transparent %d "
           "inverted %d\n", name, c.w, c.h, c.hot_x, c.hot_y,
           crc32_update(0, c.data, (size_t)bytes), crc32_update(0, c.mask, (size_t)bytes),
           black - inverted, white, clear, inverted);
    return 0;
}

static int cmd_dump_midi(const char *path)
{
    MidiSong song;
    char err[256];
    if (!midi_load_file(path, &song, err, sizeof(err))) {
        fprintf(stderr, "%s: %s\n", path, err);
        return 1;
    }
    printf("# format %d tracks %d division %d length_us %llu events %d\n", song.format,
           song.tracks, song.division, (unsigned long long)song.length_us, song.count);
    for (int i = 0; i < song.count; i++) {
        const MidiEvent *e = &song.events[i];
        printf("%u %llu %02X %02X %02X\n", e->tick, (unsigned long long)e->time_us,
               e->status, e->data1, e->data2);
    }
    midi_free(&song);
    return 0;
}

static void put_le(unsigned char *p, uint32_t v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = (unsigned char)(v >> (8 * i));
}

/* render-midi: the whole song plus a 2 s tail through the OPL3 synth,
   16-bit stereo WAV at the chip's rate. */
static int cmd_render_midi(const char *path, const char *out)
{
    MidiSong song;
    char err[256];
    if (!midi_load_file(path, &song, err, sizeof(err))) {
        fprintf(stderr, "%s: %s\n", path, err);
        return 1;
    }
    FmSynth *fm = fmsynth_create(NULL, 0);
    if (!fm) {
        midi_free(&song);
        return 1;
    }
    uint64_t frames = (song.length_us + 2000000) * OPL_RATE / 1000000;
    fmsynth_play(fm, &song);
    size_t bytes = (size_t)frames * 4;
    unsigned char *wav = xmalloc(bytes + 44);
    memcpy(wav, "RIFF", 4);
    put_le(wav + 4, (uint32_t)(bytes + 36), 4);
    memcpy(wav + 8, "WAVEfmt ", 8);
    put_le(wav + 16, 16, 4);
    put_le(wav + 20, 1, 2);
    put_le(wav + 22, 2, 2);
    put_le(wav + 24, OPL_RATE, 4);
    put_le(wav + 28, OPL_RATE * 4, 4);
    put_le(wav + 32, 4, 2);
    put_le(wav + 34, 16, 2);
    memcpy(wav + 36, "data", 4);
    put_le(wav + 40, (uint32_t)bytes, 4);
    int16_t *pcm = (int16_t *)(void *)(wav + 44);
    for (uint64_t done = 0; done < frames;) {
        int n = (int)(frames - done > 4096 ? 4096 : frames - done);
        int16_t buf[4096 * 2];
        fmsynth_render(fm, buf, n);
        for (int i = 0; i < 2 * n; i++) {
            uint16_t u = (uint16_t)buf[i];
            ((unsigned char *)pcm)[2 * (2 * done + i)] = (unsigned char)(u & 0xFF);
            ((unsigned char *)pcm)[2 * (2 * done + i) + 1] = (unsigned char)(u >> 8);
        }
        done += (uint64_t)n;
    }
    fmsynth_destroy(fm);
    int rc = write_file(out, wav, bytes + 44) == 0 ? 0 : 1;
    free(wav);
    if (rc)
        fprintf(stderr, "%s: cannot write\n", out);
    else
        printf("wrote %s (%.1f s)\n", out, (double)frames / OPL_RATE);
    return rc;
}

/* ---------- self-test ---------- */

typedef struct {
    int bitmaps, wavs, bad;
} Tally;

static int tally_blob(const char *where, const DfmValue *v, void *ctx)
{
    Tally *t = ctx;
    char err[160];
    if (is_bitmap_blob(v)) {
        const uint8_t *p;
        size_t len;
        BmpImage img;
        if (!bmp_unwrap(v->bin, (size_t)v->bin_len, &p, &len, err, sizeof(err)) ||
            !bmp_decode(p, len, &img, err, sizeof(err))) {
            fprintf(stderr, "%s: %s\n", where, err);
            t->bad++;
            return 1;
        }
        bmp_free(&img);
        t->bitmaps++;
    } else if (v->bin_len >= 4 && memcmp(v->bin, "RIFF", 4) == 0) {
        WavInfo w;
        if (!wav_parse(v->bin, (size_t)v->bin_len, &w, err, sizeof(err))) {
            fprintf(stderr, "%s: %s\n", where, err);
            t->bad++;
            return 1;
        }
        t->wavs++;
    }
    return 0;
}

/* Every proper prefix of a valid file must be rejected with a message and
   without crashing (cut points: every byte of the first 256, then a spread
   of 256 more). */
typedef bool (*ParseFn)(const unsigned char *d, size_t len, char *err, size_t errlen);

static bool parse_dfm(const unsigned char *d, size_t len, char *err, size_t errlen)
{
    int n = 0;
    DfmComponent **r = dfm_parse_checked(d, len, &n, err, errlen);
    dfm_free(r, n);
    return r != NULL;
}

static bool parse_bmp(const unsigned char *d, size_t len, char *err, size_t errlen)
{
    BmpImage img;
    bool ok = bmp_decode(d, len, &img, err, errlen);
    if (ok)
        bmp_free(&img);
    return ok;
}

static bool parse_wav(const unsigned char *d, size_t len, char *err, size_t errlen)
{
    WavInfo w;
    return wav_parse(d, len, &w, err, errlen);
}

static bool parse_mid(const unsigned char *d, size_t len, char *err, size_t errlen)
{
    MidiSong s;
    bool ok = midi_parse(d, len, &s, err, errlen);
    if (ok)
        midi_free(&s);
    return ok;
}

static int truncation(const char *what, ParseFn fn, const unsigned char *d, size_t len,
                      bool needs_all)
{
    int bad = 0;
    char err[256];
    for (int k = 0; k < 512; k++) {
        size_t cut = k < 256 ? (size_t)k : (size_t)(k - 256) * len / 256;
        if (cut >= len)
            continue;
        err[0] = 0;
        bool ok = fn(d, cut, err, sizeof(err));
        /* A bitmap may decode from a prefix if only padding was cut;
           formats whose last byte is significant must fail. */
        if ((ok && needs_all) || (!ok && !err[0])) {
            fprintf(stderr, "%s: prefix of %zu/%zu bytes %s\n", what, cut, len,
                    ok ? "was accepted" : "failed without a message");
            bad++;
        }
    }
    return bad;
}

static char *find_dir(const char *root, const char *name)
{
    char *p = resolve_asset(root, name);
    if (path_is_dir(p))
        return p;
    free(p);
    return NULL;
}

static int cmd_self_test(const char *root)
{
    int failures = 0;
    Tally t = {0};
    int scenes = 0, records = 0, songs = 0, loose = 0;

    char *frm = find_dir(root, "FRM");
    if (!frm) {
        fprintf(stderr, "%s: no FRM directory\n", root);
        return 1;
    }
    int nnames = 0;
    char **names = dir_list(frm, &nnames);
    unsigned char *sample_frm = NULL;
    size_t sample_len = 0;
    for (int k = 0; k < nnames; k++) {
        const char *fname = names[k];
        if (!str_iends(fname, ".frm"))
            continue;
        char *path = path_join(frm, fname);
        int n = 0;
        DfmComponent **recs = load_scene(path, &n);
        if (!recs) {
            failures++;
        } else {
            scenes++;
            records += n;
            for (int i = 0; i < n; i++)
                failures += walk_blobs(recs[i], fname, tally_blob, &t) ? 1 : 0;
            dfm_free(recs, n);
        }
        if (str_ieq(fname, "3047.FRM"))
            sample_frm = read_file(path, &sample_len);
        free(path);
    }
    dir_list_free(names, nnames);
    free(frm);

    const char *dirs[2] = {"WAV", "MIDI"};
    for (int k = 0; k < 2; k++) {
        char *dir = find_dir(root, dirs[k]);
        int nfiles = 0;
        char **files = dir ? dir_list(dir, &nfiles) : NULL;
        for (int f = 0; f < nfiles; f++) {
            bool mid = k == 1 && str_iends(files[f], ".mid");
            if (!mid && !(k == 0 && str_iends(files[f], ".wav")))
                continue;
            char *path = path_join(dir, files[f]);
            size_t len = 0;
            unsigned char *buf = read_file(path, &len);
            char err[256];
            if (!buf || !(mid ? parse_mid(buf, len, err, sizeof(err))
                              : parse_wav(buf, len, err, sizeof(err)))) {
                fprintf(stderr, "%s: %s\n", path, buf ? err : "cannot read");
                failures++;
            } else if (mid) {
                songs++;
            } else {
                loose++;
            }
            free(buf);
            free(path);
        }
        dir_list_free(files, nfiles);
        free(dir);
    }

    static const char *cursors[] = {"PEDZEL", "LIT_C", "LIT_W"};
    char *exe_path = resolve_asset(root, "ABC.EXE");
    size_t exe_len = 0;
    unsigned char *exe = read_file(exe_path, &exe_len);
    int ncur = 0;
    for (int i = 0; exe && i < 3; i++) {
        NeCursor c;
        if (ne_load_cursor(exe, exe_len, cursors[i], &c))
            ncur++;
        else
            failures++;
    }
    if (!exe) {
        fprintf(stderr, "%s: cannot read\n", exe_path);
        failures++;
    }
    free(exe);
    free(exe_path);

    printf("scenes %d, records %d, bitmaps %d, embedded WAVs %d, loose WAVs %d, MIDI %d, "
           "cursors %d\n", scenes, records, t.bitmaps, t.wavs, loose, songs, ncur);

    /* Truncation: one scene file, one of its bitmaps, one WAV, one MIDI. */
    if (sample_frm) {
        failures += truncation("3047.FRM", parse_dfm, sample_frm, sample_len, true);
        int n = 0;
        DfmComponent **recs = dfm_parse_checked(sample_frm, sample_len, &n, NULL, 0);
        const DfmValue *bmpv = NULL, *wavv = NULL;
        for (int i = 0; recs && i < n; i++)
            for (int j = 0; j < recs[i]->nchildren; j++) {
                const DfmComponent *c = recs[i]->children[j];
                for (int p = 0; p < c->nprops; p++) {
                    const DfmValue *v = &c->props[p].v;
                    if (v->type != DFM_BIN)
                        continue;
                    if (!bmpv && is_bitmap_blob(v))
                        bmpv = v;
                    if (!wavv && v->bin_len >= 4 && memcmp(v->bin, "RIFF", 4) == 0)
                        wavv = v;
                }
            }
        if (bmpv) {
            const uint8_t *p;
            size_t len;
            if (bmp_unwrap(bmpv->bin, (size_t)bmpv->bin_len, &p, &len, NULL, 0))
                failures += truncation("bitmap", parse_bmp, p, len, false);
        }
        if (wavv)
            failures += truncation("WAV", parse_wav, wavv->bin, (size_t)wavv->bin_len, false);
        dfm_free(recs, n);
        free(sample_frm);
    }
    char *mid_path = resolve_asset(root, "MIDI/MENU.MID");
    size_t mid_len = 0;
    unsigned char *mid = read_file(mid_path, &mid_len);
    if (mid)
        failures += truncation("MENU.MID", parse_mid, mid, mid_len, true);
    free(mid);
    free(mid_path);

    bool counts = scenes == 294 && records == 6330 && songs == 16 && ncur == 3;
    if (!counts)
        fprintf(stderr, "unexpected counts (want 294 scenes, 6330 records, 16 MIDI, 3 cursors)\n");
    printf("self-test: %s (%d failures)\n", failures || !counts ? "FAILED" : "ok", failures);
    return failures || !counts ? 1 : 0;
}

/* Unit checks that need no disc: the video clip clock (R4). */
static int unit_fail = 0;
static void expect_ms(const char *what, double got, double want)
{
    if (got < want - 0.001 || got > want + 0.001) {
        fprintf(stderr, "unit: %s: got %.1f ms, want %.1f ms\n", what, got, want);
        unit_fail++;
    }
}

static int cmd_unit(void)
{
    AvClock c;

    /* A silent clip runs on the game clock. */
    avclock_start(&c, 1000, false);
    expect_ms("silent start", avclock_time(&c, 1000, -1, 20), 0);
    expect_ms("silent 500 ms", avclock_time(&c, 1500, -1, 20), 500);

    /* With a soundtrack, clip time is the mixed position minus the latency,
       moved on by the game clock between mixer steps, never past it. */
    avclock_start(&c, 0, true);
    expect_ms("audio not heard yet", avclock_time(&c, 0, 0, 20), 0);
    expect_ms("first buffer", avclock_time(&c, 20, 20, 20), 0);
    expect_ms("between steps", avclock_time(&c, 30, 20, 20), 10);
    expect_ms("step cap", avclock_time(&c, 55, 20, 20), 20);
    expect_ms("next step", avclock_time(&c, 60, 40, 20), 20);
    expect_ms("audio stalls: picture waits", avclock_time(&c, 400, 40, 20), 40);

    /* A slow frame: the game clock jumps 500 ms and the audio moved on in
       the meantime; the clip follows the audio, not a frame counter. */
    avclock_start(&c, 0, true);
    avclock_time(&c, 100, 100, 20);
    expect_ms("after a 500 ms stall", avclock_time(&c, 600, 600, 20), 580);

    /* Audio running faster than the game clock still leads. */
    expect_ms("audio ahead", avclock_time(&c, 610, 900, 20), 880);

    /* Clip time never goes back, even if the reported position does. */
    expect_ms("no going back", avclock_time(&c, 620, 500, 20), 880);

    /* The soundtrack drains: the game clock continues from the audio. */
    avclock_start(&c, 0, true);
    avclock_time(&c, 1000, 1020, 20);
    expect_ms("drained", avclock_time(&c, 1300, -1, 20), 1300);
    expect_ms("stays on game clock", avclock_time(&c, 1400, 5000, 20), 1400);

    /* Pause freezes the clock; resume continues from the same time. */
    avclock_start(&c, 0, false);
    avclock_time(&c, 300, -1, 0);
    avclock_pause(&c, 300);
    expect_ms("paused", avclock_time(&c, 5000, -1, 0), 300);
    avclock_resume(&c, 5000);
    expect_ms("resumed", avclock_time(&c, 5100, -1, 0), 400);

    avclock_start(&c, 0, true);
    avclock_time(&c, 200, 220, 20);
    avclock_pause(&c, 200);
    expect_ms("paused with audio", avclock_time(&c, 9000, 220, 20), 200);
    avclock_resume(&c, 9000);
    expect_ms("resumed, audio not moved", avclock_time(&c, 9000, 220, 20), 200);
    expect_ms("resumed, audio moves", avclock_time(&c, 9020, 240, 20), 220);

    if (unit_fail)
        return 1;
    puts("unit: ok");
    return 0;
}

static void usage(void)
{
    fputs("usage: abc-tool dump-scene FILE.FRM\n"
          "       abc-tool dump-bmp FILE.FRM\n"
          "       abc-tool dump-wav FILE.FRM|FILE.WAV\n"
          "       abc-tool dump-cursor ABC.EXE NAME\n"
          "       abc-tool dump-midi FILE.MID\n"
          "       abc-tool render-midi FILE.MID OUT.WAV\n"
          "       abc-tool self-test DATA (folder or CD image)\n"
          "       abc-tool unit\n",
          stderr);
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "dump-scene") == 0)
        return cmd_dump_scene(argv[2]);
    if (argc == 3 && strcmp(argv[1], "dump-bmp") == 0)
        return for_each_record_blob(argv[2], bmp_line, NULL);
    if (argc == 3 && strcmp(argv[1], "dump-wav") == 0)
        return cmd_dump_wav(argv[2]);
    if (argc == 4 && strcmp(argv[1], "dump-cursor") == 0)
        return cmd_dump_cursor(argv[2], argv[3]);
    if (argc == 3 && strcmp(argv[1], "dump-midi") == 0)
        return cmd_dump_midi(argv[2]);
    if (argc == 4 && strcmp(argv[1], "render-midi") == 0)
        return cmd_render_midi(argv[2], argv[3]);
    if (argc == 2 && strcmp(argv[1], "unit") == 0)
        return cmd_unit();
    if (argc == 3 && strcmp(argv[1], "self-test") == 0)
        return cmd_self_test(argv[2]);
    usage();
    return 2;
}
