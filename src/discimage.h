#ifndef ABC_DISCIMAGE_H
#define ABC_DISCIMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Read-only ISO 9660 file system inside a CD image: a plain .iso (2048-byte
   sectors) or a raw image such as Alcohol 120%'s .mdf or a .bin (2352-byte
   sectors, Mode 1 or Mode 2 XA Form 1; 2448 with subchannel data).  Files
   are read whole into memory.  Not thread-safe: use from one thread. */

typedef struct DiscImage DiscImage;

DiscImage *disc_open(const char *path, char *err, size_t errlen);
void disc_close(DiscImage *d);

/* `path` is relative to the image root, '/' or '\' separated, matched
   without regard to case; ";1" version suffixes and the trailing '.' of
   extensionless ISO names are ignored.  "" is the root directory. */
bool disc_exists(const DiscImage *d, const char *path, bool *is_dir);
/* The stored spelling of `path` ("/FRM/3046.FRM"), or NULL. */
const char *disc_canonical(const DiscImage *d, const char *path);
unsigned char *disc_read(DiscImage *d, const char *path, size_t *len, char *err, size_t errlen);

/* Names (upper case, sorted) of the entries of directory `path`. */
typedef void (*DiscListFn)(const char *name, bool is_dir, void *ctx);
bool disc_list(const DiscImage *d, const char *path, DiscListFn fn, void *ctx);

/* True if the file at `path` starts like a CD image this reader accepts. */
bool disc_probe(const char *path);

#endif
