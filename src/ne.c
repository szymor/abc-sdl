#include "ne.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* NE layout (Microsoft "Executable-File Header Format", Win16 SDK):
     MZ header, e_lfanew (u32) at 0x3C -> NE header "NE".
     NE header +0x24: offset of the resource table (u16, from the NE header).
   Resource table:
     u16 alignment shift
     TYPEINFO { u16 type (0x8000 | id, or offset of name), u16 count, u32 0 }
       followed by count x NAMEINFO { u16 offset, u16 length (both << shift),
                                      u16 flags, u16 id (0x8000 | id, or
                                      offset of name), u32 0 }
     type 0 ends the list; length-prefixed names follow. */

static bool rd16(const unsigned char *b, size_t len, size_t off, unsigned *v)
{
    if (off > len || len - off < 2)
        return false;
    *v = (unsigned)b[off] | ((unsigned)b[off + 1] << 8);
    return true;
}

static bool rd32(const unsigned char *b, size_t len, size_t off, uint32_t *v)
{
    unsigned lo, hi;
    if (!rd16(b, len, off, &lo) || !rd16(b, len, off + 2, &hi))
        return false;
    *v = (uint32_t)lo | ((uint32_t)hi << 16);
    return true;
}

/* Compare a resource-table name (Pascal string at rt + off) to `name`. */
static bool name_matches(const unsigned char *b, size_t len, size_t rt, unsigned off,
                         const char *name)
{
    size_t p = rt + off;
    if (p >= len)
        return false;
    size_t n = b[p];
    if (p + 1 + n > len || n != strlen(name))
        return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char a = b[p + 1 + i], c = (unsigned char)name[i];
        if (a >= 'a' && a <= 'z') a = (unsigned char)(a - 32);
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
        if (a != c)
            return false;
    }
    return true;
}

bool ne_find_resource(const unsigned char *exe, size_t len, int type,
                      const char *name, const unsigned char **out, size_t *out_len)
{
    uint32_t ne;
    unsigned rt_rel, shift;
    if (!exe || len < 0x40 || exe[0] != 'M' || exe[1] != 'Z')
        return false;
    if (!rd32(exe, len, 0x3C, &ne) || ne > len || len - ne < 0x40 ||
        exe[ne] != 'N' || exe[ne + 1] != 'E')
        return false;
    if (!rd16(exe, len, ne + 0x24, &rt_rel))
        return false;
    size_t rt = ne + rt_rel;
    if (!rd16(exe, len, rt, &shift) || shift > 16)
        return false;

    long want_id = -1;
    if (name[0] == '#')
        want_id = strtol(name + 1, NULL, 10);

    size_t p = rt + 2;
    for (;;) {
        unsigned rtype, count;
        if (!rd16(exe, len, p, &rtype))
            return false;
        if (rtype == 0)
            return false;
        if (!rd16(exe, len, p + 2, &count))
            return false;
        p += 8;
        bool type_ok = (rtype & 0x8000) && (int)(rtype & 0x7FFF) == type;
        for (unsigned i = 0; i < count; i++, p += 12) {
            unsigned roff, rlen, rid;
            if (!rd16(exe, len, p, &roff) || !rd16(exe, len, p + 2, &rlen) ||
                !rd16(exe, len, p + 6, &rid))
                return false;
            if (!type_ok)
                continue;
            bool hit;
            if (rid & 0x8000)
                hit = want_id >= 0 && (long)(rid & 0x7FFF) == want_id;
            else
                hit = want_id < 0 && name_matches(exe, len, rt, rid, name);
            if (!hit)
                continue;
            size_t off = (size_t)roff << shift;
            size_t n = (size_t)rlen << shift;
            if (off > len)
                return false;
            if (n > len - off)
                n = len - off; /* the last resource may be padded past EOF */
            *out = exe + off;
            *out_len = n;
            return true;
        }
    }
}

bool ne_load_cursor(const unsigned char *exe, size_t len, const char *name, NeCursor *out)
{
    const unsigned char *grp, *cur;
    size_t glen, clen;
    if (!ne_find_resource(exe, len, NE_RT_GROUP_CURSOR, name, &grp, &glen)) {
        log_warn("cursor %s: group resource not found", name);
        return false;
    }
    /* NEWHEADER {reserved, type = 2, count} + CURSORDIRENTRY[count] (14
       bytes each); the image's resource id is the entry's last u16. */
    unsigned rtype, count, cid;
    if (!rd16(grp, glen, 2, &rtype) || !rd16(grp, glen, 4, &count) || rtype != 2 ||
        count < 1 || !rd16(grp, glen, 18, &cid)) {
        log_warn("cursor %s: bad group header", name);
        return false;
    }
    char idname[16];
    snprintf(idname, sizeof(idname), "#%u", cid);
    if (!ne_find_resource(exe, len, NE_RT_CURSOR, idname, &cur, &clen)) {
        log_warn("cursor %s: image %u not found", name, cid);
        return false;
    }
    /* Cursor image: u16 hot x, u16 hot y, BITMAPINFOHEADER, 2-entry colour
       table, XOR rows then AND rows, both bottom-up, 32-bit aligned. */
    unsigned hx, hy, planes, bpp;
    uint32_t bi_size, w, h2, clr_used;
    if (!rd16(cur, clen, 0, &hx) || !rd16(cur, clen, 2, &hy) ||
        !rd32(cur, clen, 4, &bi_size) || !rd32(cur, clen, 8, &w) ||
        !rd32(cur, clen, 12, &h2) || !rd16(cur, clen, 16, &planes) ||
        !rd16(cur, clen, 18, &bpp) || !rd32(cur, clen, 4 + 32, &clr_used)) {
        log_warn("cursor %s: truncated header", name);
        return false;
    }
    if (bi_size < 40 || bpp != 1 || planes != 1) {
        log_warn("cursor %s: unsupported format (bpp %u)", name, bpp);
        return false;
    }
    uint32_t h = h2 / 2;
    size_t stride = ((w + 31) / 32) * 4;
    if (w == 0 || h == 0 || w > 64 || h > 64 || stride * h > sizeof(out->data)) {
        log_warn("cursor %s: unsupported size %ux%u", name, w, h);
        return false;
    }
    size_t colours = clr_used ? clr_used : 2;
    size_t off = 4 + bi_size + colours * 4;
    if (off > clen || clen - off < stride * h * 2) {
        log_warn("cursor %s: truncated bits", name);
        return false;
    }
    const unsigned char *xor_bits = cur + off;
    const unsigned char *and_bits = xor_bits + stride * h;
    memset(out, 0, sizeof(*out));
    out->w = (int)w;
    out->h = (int)h;
    out->hot_x = (int)hx;
    out->hot_y = (int)hy;
    size_t row_bytes = (w + 7) / 8;
    for (uint32_t y = 0; y < h; y++) {
        const unsigned char *xr = xor_bits + (h - 1 - y) * stride;
        const unsigned char *ar = and_bits + (h - 1 - y) * stride;
        for (size_t i = 0; i < row_bytes; i++) {
            out->data[y * row_bytes + i] = xr[i];
            out->mask[y * row_bytes + i] = (unsigned char)~ar[i];
        }
    }
    return true;
}

int ne_cursor_rgba(const NeCursor *c, unsigned char *rgba)
{
    int row_bytes = (c->w + 7) / 8, inverted = 0;
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            int bit = 7 - (x % 8), i = y * row_bytes + x / 8;
            int xor_bit = (c->data[i] >> bit) & 1;
            int opaque = (c->mask[i] >> bit) & 1;   /* inverted AND bit */
            unsigned char *o = rgba + ((size_t)y * c->w + x) * 4;
            unsigned char v = (opaque && xor_bit) ? 255 : 0;
            o[0] = o[1] = o[2] = v;
            o[3] = opaque ? 255 : 0;
            if (!opaque && xor_bit) {
                o[3] = 255;   /* "invert": not used by the disc's cursors */
                inverted++;
            }
        }
    return inverted;
}
