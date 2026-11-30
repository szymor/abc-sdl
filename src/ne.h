#ifndef ABC_NE_H
#define ABC_NE_H

#include <stdbool.h>
#include <stddef.h>

/* Minimal reader for resources in a Win16 NE executable (the user's
   ABC.EXE).  Nothing from the executable is stored in the repository; the
   port reads what it needs at run time. */

#define NE_RT_CURSOR 1
#define NE_RT_GROUP_CURSOR 12

/* Find a resource by integer type and name ("PEDZEL") or "#<id>" for an
   integer id.  On success *out points into exe (no copy). */
bool ne_find_resource(const unsigned char *exe, size_t len, int type,
                      const char *name, const unsigned char **out, size_t *out_len);

/* A monochrome cursor converted to SDL_CreateCursor()'s layout: top-down,
   MSB-first rows; data bit 1 = black/XOR, mask bit 1 = opaque. */
typedef struct NeCursor {
    int w, h, hot_x, hot_y;
    unsigned char data[512];
    unsigned char mask[512];
} NeCursor;

/* Load RT_GROUP_CURSOR `name` and its first RT_CURSOR image. */
bool ne_load_cursor(const unsigned char *exe, size_t len, const char *name, NeCursor *out);

#endif
