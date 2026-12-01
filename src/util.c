#define _GNU_SOURCE
#include "util.h"
#include "discimage.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#ifdef __ANDROID__
#include <android/log.h>
#endif
#ifdef _WIN32
#include <direct.h>
#endif

void log_info(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    char buf[2048];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __android_log_write(ANDROID_LOG_INFO, "abc", buf);
#else
    fputs("[abc] ", stdout);
    vfprintf(stdout, fmt, ap);
    fputc('\n', stdout);
    fflush(stdout);
#endif
    va_end(ap);
}

void log_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    char buf[2048];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __android_log_write(ANDROID_LOG_WARN, "abc", buf);
#else
    fputs("[abc] warning: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    fflush(stderr);
#endif
    va_end(ap);
}

void log_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
#ifdef __ANDROID__
    char buf[2048];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __android_log_write(ANDROID_LOG_ERROR, "abc", buf);
#else
    fputs("[abc] error: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    fflush(stderr);
#endif
    va_end(ap);
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        log_error("out of memory");
        abort();
    }
    return p;
}

void *xcalloc(size_t n, size_t s)
{
    void *p = calloc(n ? n : 1, s ? s : 1);
    if (!p) {
        log_error("out of memory");
        abort();
    }
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        log_error("out of memory");
        abort();
    }
    return q;
}

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

/* ---- paths inside CD images ----
   "IMAGE|MEMBER" names MEMBER ('/'-separated, from the image root) inside
   the CD image file IMAGE (src/discimage.c).  A content root may be an
   image file itself ("…/ABC.mdf") or a folder inside one ("…/ABC.mdf|/ABC").
   Opened images stay open, cached by file name. */

#define MAX_IMAGES 4
static struct {
    char *path;
    DiscImage *disc;
} images[MAX_IMAGES];

/* The descriptor number of a "/proc/self/fd/N" path, or -1. */
static int fd_path(const char *path)
{
#ifndef _WIN32
    static const char prefix[] = "/proc/self/fd/";
    if (path && strncmp(path, prefix, sizeof(prefix) - 1) == 0) {
        const char *p = path + sizeof(prefix) - 1;
        char *end = NULL;
        long n = strtol(p, &end, 10);
        if (end != p && *end == 0 && n >= 0 && n < 1000000)
            return (int)n;
    }
#else
    (void)path;
#endif
    return -1;
}

FILE *image_fopen(const char *path)
{
#ifndef _WIN32
    int fd = fd_path(path);
    if (fd >= 0) {
        int copy = dup(fd);
        FILE *f = copy >= 0 ? fdopen(copy, "rb") : NULL;
        if (!f) {
            if (copy >= 0)
                close(copy);
            return NULL;
        }
        /* dup() shares the file position with every other copy, so no
           stream may trust a buffer across seeks: read unbuffered (each
           read already seeks to its sector first). */
        setvbuf(f, NULL, _IONBF, 0);
        return f;
    }
#endif
    return fopen(path, "rb");
}

bool image_is_regular(const char *path)
{
    struct stat st;
#ifndef _WIN32
    int fd = fd_path(path);
    if (fd >= 0)
        return fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
#endif
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static bool is_regular_file(const char *path)
{
    return image_is_regular(path);
}

static DiscImage *image_get(const char *image_path)
{
    for (int i = 0; i < MAX_IMAGES; i++)
        if (images[i].path && strcmp(images[i].path, image_path) == 0)
            return images[i].disc;
    if (!is_regular_file(image_path))
        return NULL;
    char err[256];
    DiscImage *d = disc_open(image_path, err, sizeof(err));
    if (!d)
        return NULL;
    int slot = 0;
    for (int i = 0; i < MAX_IMAGES; i++)
        if (!images[i].path) {
            slot = i;
            break;
        }
    if (images[slot].path) {
        disc_close(images[slot].disc);
        free(images[slot].path);
    }
    images[slot].path = xstrdup(image_path);
    images[slot].disc = d;
    return d;
}

/* Split "IMAGE|MEMBER"; also accepts a bare image file (member = root).
   Returns the image (and its file name in *image_out, to free) or NULL. */
static DiscImage *image_split(const char *path, char **image_out, const char **member)
{
    const char *bar = strchr(path, '|');
    char *image = bar ? xstrdup(path) : NULL;
    if (bar)
        image[bar - path] = 0;
    else if (is_regular_file(path))
        image = xstrdup(path);
    else
        return NULL;
    DiscImage *d = image_get(image);
    if (!d) {
        free(image);
        return NULL;
    }
    *image_out = image;
    *member = bar ? bar + 1 : "";
    return d;
}

bool path_is_image(const char *path)
{
    char *image = NULL;
    const char *member;
    DiscImage *d = image_split(path, &image, &member);
    free(image);
    return d != NULL;
}

bool path_is_dir(const char *path)
{
    char *image = NULL;
    const char *member;
    DiscImage *d = image_split(path, &image, &member);
    if (d) {
        bool dir = false;
        bool ok = disc_exists(d, member, &dir) && dir;
        free(image);
        return ok;
    }
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

typedef struct {
    char **names;
    int n, cap;
} NameList;

static void collect(const char *name, bool is_dir, void *ctx)
{
    (void)is_dir;
    NameList *l = ctx;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->names = xrealloc(l->names, (size_t)l->cap * sizeof(char *));
    }
    l->names[l->n++] = xstrdup(name);
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

char **dir_list(const char *path, int *count)
{
    NameList l = {0};
    char *image = NULL;
    const char *member;
    DiscImage *d = image_split(path, &image, &member);
    if (d) {
        disc_list(d, member, collect, &l);
        free(image);
    } else {
        DIR *dir = opendir(path);
        if (dir) {
            struct dirent *e;
            while ((e = readdir(dir)))
                if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
                    collect(e->d_name, false, &l);
            closedir(dir);
        }
    }
    if (l.n)
        qsort(l.names, (size_t)l.n, sizeof(char *), cmp_str);
    *count = l.n;
    return l.names;
}

void dir_list_free(char **names, int count)
{
    for (int i = 0; i < count; i++)
        free(names[i]);
    free(names);
}

unsigned char *read_file(const char *path, size_t *len_out)
{
    if (strchr(path, '|')) {
        char *image = NULL;
        const char *member;
        DiscImage *d = image_split(path, &image, &member);
        if (!d)
            return NULL;
        size_t len = 0;
        unsigned char *buf = disc_read(d, member, &len, NULL, 0);
        free(image);
        if (buf && len_out)
            *len_out = len;
        return buf;
    }
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long n = ftell(f);
    if (n < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    unsigned char *buf = xmalloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) {
        free(buf);
        return NULL;
    }
    buf[n] = 0;
    if (len_out)
        *len_out = (size_t)n;
    return buf;
}

int write_file(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    size_t got = fwrite(data, 1, len, f);
    int rc = fclose(f);
    return (got == len && rc == 0) ? 0 : -1;
}

bool str_ieq(const char *a, const char *b)
{
    return a && b && strcasecmp(a, b) == 0;
}

bool str_icontains(const char *haystack, const char *needle)
{
    if (!haystack || !needle)
        return false;
    if (!*needle)
        return true;
    for (const char *h = haystack; *h; h++) {
        const char *a = h;
        const char *b = needle;
        while (*a && *b &&
               tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (!*b)
            return true;
    }
    return false;
}

bool str_iends(const char *s, const char *suffix)
{
    if (!s || !suffix)
        return false;
    size_t ls = strlen(s), lf = strlen(suffix);
    return ls >= lf && strcasecmp(s + ls - lf, suffix) == 0;
}

char *str_lower(char *s)
{
    for (char *p = s; *p; p++)
        if (*p >= 'A' && *p <= 'Z')
            *p = (char)(*p - 'A' + 'a');
    return s;
}

char *path_join(const char *root, const char *rel)
{
    size_t a = strlen(root), b = strlen(rel);
    char *out = xmalloc(a + b + 3);
    memcpy(out, root, a);
    size_t n = a;
    /* A bare CD image file as root: continue inside it. */
    if (!strchr(root, '|') && image_get(root))
        out[n++] = '|';
    if (n && out[n - 1] != '/')
        out[n++] = '/';
    memcpy(out + n, rel, b + 1);
    return out;
}

static char *find_ci(const char *dir, const char *name)
{
    DIR *d = opendir(dir);
    if (!d)
        return NULL;
    struct dirent *e;
    char *found = NULL;
    while ((e = readdir(d))) {
        if (strcasecmp(e->d_name, name) == 0) {
            found = xstrdup(e->d_name);
            break;
        }
    }
    closedir(d);
    return found;
}

char *resolve_asset(const char *root, const char *win_path)
{
    if (!win_path || !*win_path) {
        return xstrdup("");
    }
    {
        char *image = NULL;
        const char *base;
        DiscImage *d = image_split(root, &image, &base);
        if (d) {
            /* Inside an image: join, then use the stored spelling. */
            size_t n = strlen(base) + strlen(win_path) + 2;
            char *member = xmalloc(n);
            snprintf(member, n, "%s/%s", base, win_path);
            for (char *p = member; *p; p++)
                if (*p == '\\')
                    *p = '/';
            const char *canon = disc_canonical(d, member);
            size_t m = strlen(image) + strlen(canon ? canon : member) + 2;
            char *out = xmalloc(m);
            snprintf(out, m, "%s|%s", image, canon ? canon : member);
            free(member);
            free(image);
            return out;
        }
    }
    /* Normalise separators and strip a leading separator/Drive. */
    char *clean = xstrdup(win_path);
    for (char *p = clean; *p; p++)
        if (*p == '\\')
            *p = '/';
    char *start = clean;
    while (*start == '/')
        start++;
    if (start[0] && start[1] == ':')
        start += 2;
    while (*start == '/')
        start++;

    char *result = xstrdup(root);
    char *save = NULL;
    char *seg = strtok_r(start, "/", &save);
    while (seg) {
        char *real = find_ci(result, seg);
        char *next;
        if (real) {
            next = path_join(result, real);
            free(real);
        } else {
            next = path_join(result, seg);
        }
        free(result);
        result = next;
        seg = strtok_r(NULL, "/", &save);
    }
    free(clean);
    return result;
}

bool path_exists(const char *path)
{
    if (path && strchr(path, '|')) {
        char *image = NULL;
        const char *member;
        DiscImage *d = image_split(path, &image, &member);
        bool ok = d && disc_exists(d, member, NULL);
        free(image);
        return ok;
    }
    struct stat st;
    return path && *path && stat(path, &st) == 0;
}

char *resolve_asset_fallback(const char *root, const char *addon, const char *win_path)
{
    char *primary = resolve_asset(root, win_path);
    if (path_exists(primary))
        return primary;
    if (addon && *addon) {
        char *fallback = resolve_asset(addon, win_path);
        if (path_exists(fallback)) {
            free(primary);
            return fallback;
        }
        free(fallback);
    }
    return primary;
}

static int make_dir(const char *path)
{
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0777);
#endif
}

int mkdir_p(const char *path)
{
    char *tmp = xstrdup(path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            if (make_dir(tmp) != 0 && errno != EEXIST) {
                free(tmp);
                return -1;
            }
            *p = '/';
        }
    }
    int rc = 0;
    if (make_dir(tmp) != 0 && errno != EEXIST)
        rc = -1;
    free(tmp);
    return rc;
}

uint32_t crc32_update(uint32_t crc, const void *data, size_t len)
{
    static uint32_t table[256];
    static int ready = 0;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = 1;
    }
    const unsigned char *p = data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++)
        crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
