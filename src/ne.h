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

/* A monochrome cursor, rows top-down, MSB first: `data` is the XOR mask and
   `mask` the inverted AND mask (1 = opaque).  Use ne_cursor_rgba() for
   pixels: these are not SDL_CreateCursor()'s bit meanings. */
typedef struct NeCursor {
    int w, h, hot_x, hot_y;
    unsigned char data[512];
    unsigned char mask[512];
} NeCursor;

/* Load RT_GROUP_CURSOR `name` and its first RT_CURSOR image. */
bool ne_load_cursor(const unsigned char *exe, size_t len, const char *name, NeCursor *out);

/* Pixels of a cursor as R,G,B,A bytes (w*h*4), by the Windows rule
   screen = (screen AND and_bit) XOR xor_bit:
     AND 0, XOR 0 -> black      AND 0, XOR 1 -> white
     AND 1, XOR 0 -> transparent
     AND 1, XOR 1 -> inverted screen (no disc cursor uses it; drawn black
                     and counted in the return value). */
int ne_cursor_rgba(const NeCursor *c, unsigned char *rgba);

#endif
