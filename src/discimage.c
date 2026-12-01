#include "discimage.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "util.h"

/* ISO 9660 (ECMA-119):
     the Primary Volume Descriptor is logical sector 16: type 1, "CD001",
     u32 both-endian volume size at 80, u16 logical block size at 128 (must
     be 2048 here), and the root directory record at 156.
   A directory record: u8 length, u8 extended attribute length, both-endian
   u32 extent LBA at 2, both-endian u32 data length at 10, flags at 25
   (bit 1 = directory), u8 name length at 32, name at 33.  Records never
   cross a sector; a zero length byte means "skip to the next sector".
   Names "0x00" and "0x01" are "." and "..".
   Raw CD sectors (ECMA-130): 12-byte sync (00 FF x10 00), 4-byte header
   whose last byte is the mode; Mode 1 user data at 16, Mode 2 XA Form 1 at
   24 (after an 8-byte subheader).  The disc of Moje Pierwsze ABC is a
   2352-byte Mode 2 XA image. */

#define SECTOR 2048
#define MAX_ENTRIES 200000
#define MAX_DEPTH 32

typedef struct {
    char *path;    /* stored spelling, "/FRM/3046.FRM" */
    char *key;     /* lookup key: upper case, no ";1", no trailing '.' */
    uint32_t lba, size;
    bool dir;
} Entry;

struct DiscImage {
    FILE *f;
    int raw_size;      /* bytes per sector in the file */
    int payload;       /* offset of the 2048 data bytes inside it */
    uint64_t sectors;  /* sectors in the file */
    Entry *e;
    int n, cap;
};

static void fail(char *err, size_t errlen, const char *fmt, ...)
{
    if (!err || !errlen)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

static int seek64(FILE *f, uint64_t off)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

static uint64_t file_size(FILE *f)
{
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END) != 0)
        return 0;
    long long n = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END) != 0)
        return 0;
    off_t n = ftello(f);
#endif
    return n > 0 ? (uint64_t)n : 0;
}

static bool read_sector(const DiscImage *d, uint32_t lba, unsigned char *out)
{
    if (lba >= d->sectors)
        return false;
    uint64_t off = (uint64_t)lba * (uint64_t)d->raw_size + (uint64_t)d->payload;
    return seek64(d->f, off) == 0 && fread(out, 1, SECTOR, d->f) == SECTOR;
}

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Lookup key of a path: '/' separators, leading '/', upper case, and per
   component no ";N" suffix and no trailing '.'. */
static char *make_key(const char *path)
{
    size_t n = strlen(path);
    char *k = xmalloc(n + 2);
    size_t o = 0;
    const char *p = path;
    if (p[0] && p[1] == ':')
        p += 2;
    k[o++] = '/';
    while (*p) {
        while (*p == '/' || *p == '\\')
            p++;
        if (!*p)
            break;
        size_t start = o;
        while (*p && *p != '/' && *p != '\\')
            k[o++] = (char)toupper((unsigned char)*p++);
        k[o] = 0;
        char *semi = strchr(k + start, ';');
        if (semi)
            o = (size_t)(semi - k);
        while (o > start + 1 && k[o - 1] == '.')
            o--;
        k[o++] = '/';
    }
    if (o > 1)
        o--;               /* drop the trailing separator */
    k[o] = 0;
    return k;
}

static void add_entry(DiscImage *d, const char *path, uint32_t lba, uint32_t size, bool dir)
{
    if (d->n == d->cap) {
        d->cap = d->cap ? d->cap * 2 : 256;
        d->e = xrealloc(d->e, (size_t)d->cap * sizeof(*d->e));
    }
    Entry *e = &d->e[d->n++];
    e->path = xstrdup(path);
    e->key = make_key(path);
    e->lba = lba;
    e->size = size;
    e->dir = dir;
}

static bool walk(DiscImage *d, const char *dir_path, uint32_t lba, uint32_t size, int depth,
                 char *err, size_t errlen)
{
    if (depth > MAX_DEPTH) {
        fail(err, errlen, "directories nested deeper than %d", MAX_DEPTH);
        return false;
    }
    uint32_t nsec = (size + SECTOR - 1) / SECTOR;
    if ((uint64_t)lba + nsec > d->sectors) {
        fail(err, errlen, "directory %s at sector %u lies past the end of the image",
             dir_path[0] ? dir_path : "/", lba);
        return false;
    }
    unsigned char sec[SECTOR];
    for (uint32_t s = 0; s < nsec; s++) {
        if (!read_sector(d, lba + s, sec)) {
            fail(err, errlen, "cannot read sector %u", lba + s);
            return false;
        }
        size_t i = 0;
        while (i < SECTOR) {
            unsigned len = sec[i];
            if (len == 0)
                break;
            if (len < 34 || i + len > SECTOR || 33u + sec[i + 32] > len) {
                fail(err, errlen, "bad directory record in sector %u", lba + s);
                return false;
            }
            const unsigned char *r = sec + i;
            unsigned nlen = r[32];
            i += len;
            if (nlen == 1 && (r[33] == 0 || r[33] == 1))
                continue;              /* "." and ".." */
            if (d->n >= MAX_ENTRIES) {
                fail(err, errlen, "more than %d entries", MAX_ENTRIES);
                return false;
            }
            char name[256];
            memcpy(name, r + 33, nlen);
            name[nlen] = 0;
            char *semi = strchr(name, ';');
            if (semi)
                *semi = 0;
            size_t nl = strlen(name);
            if (nl > 1 && name[nl - 1] == '.')
                name[nl - 1] = 0;
            size_t plen = strlen(dir_path) + strlen(name) + 2;
            char *path = xmalloc(plen);
            snprintf(path, plen, "%s/%s", dir_path, name);
            bool is_dir = (r[25] & 2) != 0;
            uint32_t elba = le32(r + 2), esize = le32(r + 10);
            add_entry(d, path, elba, esize, is_dir);
            bool ok = !is_dir || walk(d, path, elba, esize, depth + 1, err, errlen);
            free(path);
            if (!ok)
                return false;
        }
    }
    return true;
}

static int cmp_entry(const void *a, const void *b)
{
    return strcmp(((const Entry *)a)->key, ((const Entry *)b)->key);
}

/* Find the sector layout: the PVD ("\x01CD001") must appear at logical
   sector 16 in the 2048 data bytes. */
static bool detect(DiscImage *d)
{
    static const int layouts[][2] = {{2048, 0}, {2352, 16}, {2352, 24}, {2448, 16}, {2448, 24}};
    uint64_t size = file_size(d->f);
    for (size_t k = 0; k < sizeof(layouts) / sizeof(layouts[0]); k++) {
        d->raw_size = layouts[k][0];
        d->payload = layouts[k][1];
        d->sectors = size / (uint64_t)d->raw_size;
        unsigned char sec[SECTOR];
        if (d->sectors <= 16 || !read_sector(d, 16, sec))
            continue;
        if (sec[0] != 1 || memcmp(sec + 1, "CD001", 5) != 0)
            continue;
        if (d->raw_size != SECTOR) {
            /* Raw sector: check the sync pattern and the mode byte. */
            unsigned char hdr[16];
            static const unsigned char sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                                   0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
            if (seek64(d->f, 16ull * (uint64_t)d->raw_size) != 0 || fread(hdr, 1, 16, d->f) != 16 ||
                memcmp(hdr, sync, 12) != 0 || hdr[15] != (d->payload == 16 ? 1 : 2))
                continue;
        }
        return true;
    }
    return false;
}

DiscImage *disc_open(const char *path, char *err, size_t errlen)
{
    FILE *f = image_fopen(path);
    if (!f) {
        fail(err, errlen, "cannot open %s", path);
        return NULL;
    }
    DiscImage *d = xcalloc(1, sizeof(*d));
    d->f = f;
    if (!detect(d)) {
        fail(err, errlen, "%s: no ISO 9660 volume (not a CD image, or an unsupported layout)", path);
        disc_close(d);
        return NULL;
    }
    unsigned char pvd[SECTOR];
    read_sector(d, 16, pvd);
    unsigned bs = (unsigned)pvd[128] | ((unsigned)pvd[129] << 8);
    if (bs != SECTOR) {
        fail(err, errlen, "%s: logical block size %u is not supported", path, bs);
        disc_close(d);
        return NULL;
    }
    const unsigned char *root = pvd + 156;
    add_entry(d, "", le32(root + 2), le32(root + 10), true);
    if (!walk(d, "", le32(root + 2), le32(root + 10), 0, err, errlen)) {
        disc_close(d);
        return NULL;
    }
    qsort(d->e, (size_t)d->n, sizeof(*d->e), cmp_entry);
    return d;
}

void disc_close(DiscImage *d)
{
    if (!d)
        return;
    for (int i = 0; i < d->n; i++) {
        free(d->e[i].path);
        free(d->e[i].key);
    }
    free(d->e);
    if (d->f)
        fclose(d->f);
    free(d);
}

static const Entry *find(const DiscImage *d, const char *path)
{
    char *key = make_key(path);
    Entry probe = {.key = key};
    const Entry *e = bsearch(&probe, d->e, (size_t)d->n, sizeof(*d->e), cmp_entry);
    free(key);
    return e;
}

bool disc_exists(const DiscImage *d, const char *path, bool *is_dir)
{
    const Entry *e = find(d, path);
    if (e && is_dir)
        *is_dir = e->dir;
    return e != NULL;
}

const char *disc_canonical(const DiscImage *d, const char *path)
{
    const Entry *e = find(d, path);
    return e ? e->path : NULL;
}

unsigned char *disc_read(DiscImage *d, const char *path, size_t *len, char *err, size_t errlen)
{
    const Entry *e = find(d, path);
    if (!e || e->dir) {
        fail(err, errlen, "%s: no such file in the image", path);
        return NULL;
    }
    uint32_t nsec = (e->size + SECTOR - 1) / SECTOR;
    if ((uint64_t)e->lba + nsec > d->sectors) {
        fail(err, errlen, "%s lies past the end of the image", path);
        return NULL;
    }
    unsigned char *buf = xmalloc((size_t)nsec * SECTOR + 1);
    if (d->raw_size == SECTOR) {
        /* Cooked image: one contiguous read. */
        if (seek64(d->f, (uint64_t)e->lba * SECTOR) != 0 ||
            fread(buf, 1, (size_t)nsec * SECTOR, d->f) != (size_t)nsec * SECTOR) {
            free(buf);
            fail(err, errlen, "%s: read error", path);
            return NULL;
        }
    } else {
        for (uint32_t s = 0; s < nsec; s++)
            if (!read_sector(d, e->lba + s, buf + (size_t)s * SECTOR)) {
                free(buf);
                fail(err, errlen, "%s: read error at sector %u", path, e->lba + s);
                return NULL;
            }
    }
    buf[e->size] = 0;
    *len = e->size;
    return buf;
}

bool disc_list(const DiscImage *d, const char *path, DiscListFn fn, void *ctx)
{
    const Entry *dir = find(d, path);
    if (!dir || !dir->dir)
        return false;
    size_t plen = strlen(dir->key);
    for (int i = 0; i < d->n; i++) {
        const char *k = d->e[i].key;
        if (strncmp(k, dir->key, plen) != 0)
            continue;
        const char *rest = k + plen;
        if (plen == 1)
            rest = k + 1;      /* root key is "/" */
        else if (*rest == '/')
            rest++;
        else
            continue;
        if (!*rest || strchr(rest, '/'))
            continue;
        fn(rest, d->e[i].dir, ctx);
    }
    return true;
}

bool disc_probe(const char *path)
{
    DiscImage *d = xcalloc(1, sizeof(*d));
    d->f = image_fopen(path);
    bool ok = d->f && detect(d);
    disc_close(d);
    return ok;
}
