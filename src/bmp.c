#include "bmp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* Layout (Microsoft "Bitmap Storage", Win32 SDK):
     BITMAPFILEHEADER (14 bytes): "BM", u32 size, u32 reserved, u32 offset
     BITMAPINFOHEADER (>= 40 bytes): u32 size, s32 width, s32 height
       (negative = top-down), u16 planes, u16 bpp, u32 compression,
       u32 image size, s32 x/y resolution, u32 colours used, u32 important
     colour table: RGBQUAD (B G R 0) x colours used (0 = 2^bpp)
     pixel rows, bottom-up unless the height is negative, each padded to a
     multiple of 4 bytes; or an RLE8/RLE4 stream.
   bfSize is not checked: one disc bitmap has bytes after its declared size,
   and Windows itself ignores the field. */

enum { BI_RGB = 0, BI_RLE8 = 1, BI_RLE4 = 2 };

static void fail(char *err, size_t errlen, const char *fmt, ...)
{
    if (!err || !errlen)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

static uint32_t u16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool bmp_unwrap(const uint8_t *blob, size_t n, const uint8_t **bmp, size_t *len,
                char *err, size_t errlen)
{
    if (n >= 2 && blob[0] == 'B' && blob[1] == 'M') {
        *bmp = blob;
        *len = n;
        return true;
    }
    if (n >= 12 && memcmp(blob, "\x07TBitmap", 8) == 0) {
        if (u32(blob + 8) != n - 12) {
            fail(err, errlen, "TPicture length %u does not match blob size %zu",
                 u32(blob + 8), n - 12);
            return false;
        }
        *bmp = blob + 12;
        *len = n - 12;
        return true;
    }
    if (n >= 6 && blob[4] == 'B' && blob[5] == 'M') {
        if (u32(blob) != n - 4) {
            fail(err, errlen, "TBitmap length %u does not match blob size %zu", u32(blob), n - 4);
            return false;
        }
        *bmp = blob + 4;
        *len = n - 4;
        return true;
    }
    fail(err, errlen, "not a bitmap blob");
    return false;
}

/* Write pixel (x, y) of a bottom-up or top-down source into the top-down
   output. */
static void put_index(BmpImage *img, bool topdown, int x, int y, uint8_t v)
{
    int row = topdown ? y : img->h - 1 - y;
    img->index[(size_t)row * img->w + x] = v;
}

static bool decode_rle(const uint8_t *p, size_t n, BmpImage *img, bool rle4, bool topdown,
                       char *err, size_t errlen)
{
    size_t i = 0;
    int x = 0, y = 0;
    for (;;) {
        if (n - i < 2) {
            fail(err, errlen, "RLE stream ends without end-of-bitmap");
            return false;
        }
        uint8_t a = p[i], b = p[i + 1];
        i += 2;
        if (a > 0) {                 /* encoded run of a pixels */
            if (y >= img->h || x + a > img->w) {
                fail(err, errlen, "RLE run outside the bitmap at %d,%d", x, y);
                return false;
            }
            for (int k = 0; k < a; k++) {
                uint8_t v = rle4 ? (uint8_t)((k & 1) ? (b & 0x0F) : (b >> 4)) : b;
                put_index(img, topdown, x++, y, v);
            }
        } else if (b == 0) {         /* end of line */
            x = 0;
            y++;
        } else if (b == 1) {         /* end of bitmap */
            return true;
        } else if (b == 2) {         /* delta */
            if (n - i < 2) {
                fail(err, errlen, "RLE delta truncated");
                return false;
            }
            x += p[i];
            y += p[i + 1];
            i += 2;
        } else {                     /* absolute run of b pixels */
            size_t bytes = rle4 ? ((size_t)b + 1) / 2 : b;
            size_t padded = (bytes + 1) & ~(size_t)1;
            if (n - i < padded || y >= img->h || x + b > img->w) {
                fail(err, errlen, "RLE absolute run outside the data or bitmap at %d,%d", x, y);
                return false;
            }
            for (int k = 0; k < b; k++) {
                uint8_t v = rle4 ? (uint8_t)((k & 1) ? (p[i + k / 2] & 0x0F) : (p[i + k / 2] >> 4))
                                 : p[i + k];
                put_index(img, topdown, x++, y, v);
            }
            i += padded;
        }
    }
}

bool bmp_decode(const uint8_t *d, size_t len, BmpImage *out, char *err, size_t errlen)
{
    memset(out, 0, sizeof(*out));
    if (len < 14 + 40 || d[0] != 'B' || d[1] != 'M') {
        fail(err, errlen, "not a BMP file");
        return false;
    }
    uint32_t off = u32(d + 10);
    uint32_t hsize = u32(d + 14);
    if (hsize < 40 || hsize > len - 14) {
        fail(err, errlen, "unsupported info header size %u", hsize);
        return false;
    }
    int32_t w = (int32_t)u32(d + 18), h = (int32_t)u32(d + 22);
    uint32_t planes = u16(d + 26), bpp = u16(d + 28), comp = u32(d + 30);
    uint32_t clr_used = u32(d + 46);
    if (planes != 1 || w <= 0 || h == 0 || w > 16384 || h > 16384 || h < -16384) {
        fail(err, errlen, "bad dimensions %dx%d or planes %u", w, h, planes);
        return false;
    }
    bool topdown = h < 0;
    if (topdown)
        h = -h;
    if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24)) {
        fail(err, errlen, "unsupported %u bits per pixel", bpp);
        return false;
    }
    if (!(comp == BI_RGB || (comp == BI_RLE8 && bpp == 8) || (comp == BI_RLE4 && bpp == 4))) {
        fail(err, errlen, "unsupported compression %u for %u bpp", comp, bpp);
        return false;
    }
    if (topdown && comp != BI_RGB) {
        fail(err, errlen, "top-down RLE bitmaps are invalid");
        return false;
    }
    out->w = w;
    out->h = h;
    out->bpp = (int)bpp;
    out->indexed = bpp <= 8;
    if (out->indexed) {
        uint32_t ncol = clr_used ? clr_used : (1u << bpp);
        if (ncol > (1u << bpp)) {
            fail(err, errlen, "palette of %u colours for %u bpp", ncol, bpp);
            return false;
        }
        size_t pal = 14 + (size_t)hsize;
        if (pal + (size_t)ncol * 4 > len || off < pal + (size_t)ncol * 4) {
            fail(err, errlen, "colour table runs into the pixel data or past the end");
            return false;
        }
        out->ncolors = (int)ncol;
        for (uint32_t k = 0; k < ncol; k++) {
            out->palette[k][0] = d[pal + k * 4 + 2];
            out->palette[k][1] = d[pal + k * 4 + 1];
            out->palette[k][2] = d[pal + k * 4 + 0];
        }
        /* Indices past the declared palette stay black: 9 disc bitmaps use
           them (for black outlines).  Port rule; the original's GDI result
           is to be confirmed (REPAIR_PLAN R3). */
    }
    if (off > len) {
        fail(err, errlen, "pixel data offset %u past the end (%zu bytes)", off, len);
        return false;
    }
    const uint8_t *px = d + off;
    size_t avail = len - off;
    if (out->indexed) {
        out->index = xcalloc((size_t)w * (size_t)h, 1);
        if (comp != BI_RGB) {
            if (!decode_rle(px, avail, out, comp == BI_RLE4, topdown, err, errlen)) {
                bmp_free(out);
                return false;
            }
            return true;
        }
        size_t stride = (((size_t)w * bpp + 31) / 32) * 4;
        if (stride * (size_t)h > avail) {
            fail(err, errlen, "pixel data truncated: need %zu bytes, have %zu", stride * (size_t)h, avail);
            bmp_free(out);
            return false;
        }
        for (int y = 0; y < h; y++) {
            const uint8_t *row = px + stride * (size_t)y;
            for (int x = 0; x < w; x++) {
                uint8_t v;
                if (bpp == 8)
                    v = row[x];
                else if (bpp == 4)
                    v = (uint8_t)((x & 1) ? (row[x / 2] & 0x0F) : (row[x / 2] >> 4));
                else
                    v = (uint8_t)((row[x / 8] >> (7 - (x % 8))) & 1);
                put_index(out, topdown, x, y, v);
            }
        }
        return true;
    }
    size_t stride = (((size_t)w * 24 + 31) / 32) * 4;
    if (stride * (size_t)h > avail) {
        fail(err, errlen, "pixel data truncated: need %zu bytes, have %zu", stride * (size_t)h, avail);
        return false;
    }
    out->rgb = xmalloc((size_t)w * (size_t)h * 3);
    for (int y = 0; y < h; y++) {
        const uint8_t *row = px + stride * (size_t)y;
        int dst = topdown ? y : h - 1 - y;
        for (int x = 0; x < w; x++) {
            uint8_t *o = out->rgb + ((size_t)dst * w + x) * 3;
            o[0] = row[x * 3 + 2];
            o[1] = row[x * 3 + 1];
            o[2] = row[x * 3 + 0];
        }
    }
    return true;
}

void bmp_free(BmpImage *img)
{
    free(img->index);
    free(img->rgb);
    memset(img, 0, sizeof(*img));
}
