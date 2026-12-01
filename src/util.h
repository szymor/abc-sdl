#ifndef ABC_UTIL_H
#define ABC_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

void log_info(const char *fmt, ...);
void log_warn(const char *fmt, ...);
void log_error(const char *fmt, ...);

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t s);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);

unsigned char *read_file(const char *path, size_t *len_out);

/* Open a CD image for reading.  "/proc/self/fd/N" names a descriptor the
   host already opened (Android passes the image the user picked this way):
   it is used directly, not reopened by path, since a reopen rechecks the
   underlying file's permissions.  Anything else is fopen(path, "rb"). */
FILE *image_fopen(const char *path);
/* True if `path` (or the descriptor it names, as above) is a regular file. */
bool image_is_regular(const char *path);
int write_file(const char *path, const void *data, size_t len);

bool str_ieq(const char *a, const char *b);
bool str_icontains(const char *haystack, const char *needle);
bool str_iends(const char *s, const char *suffix);
char *str_lower(char *s);

/* Resolve a Windows-style scene path ("\\WAV\\7ck.WAV") inside root,
   case-insensitively.  `root` may be a folder, a CD image file or a folder
   inside one.  Returns a malloc'ed path (an "IMAGE|MEMBER" path for
   images). */
char *resolve_asset(const char *root, const char *win_path);

/* Same, but search `addon` after `root` if the file is absent from root. */
char *resolve_asset_fallback(const char *root, const char *addon, const char *win_path);

/* Return true if path names an existing file (or other filesystem object).
   Paths may point inside a CD image: "IMAGE|/MEMBER" (see util.c). */
bool path_exists(const char *path);
bool path_is_dir(const char *path);
/* True if `path` is a CD image file, or a folder inside one. */
bool path_is_image(const char *path);
/* Sorted entry names of a directory (on disk or inside an image). */
char **dir_list(const char *path, int *count);
void dir_list_free(char **names, int count);

/* Join root + "/" + rel. */
char *path_join(const char *root, const char *rel);

/* CRC-32 (IEEE 802.3, as zlib.crc32); pass 0 to start, the result to
   continue. */
uint32_t crc32_update(uint32_t crc, const void *data, size_t len);

/* Create directory (ignoring EEXIST). */
int mkdir_p(const char *path);

#endif
