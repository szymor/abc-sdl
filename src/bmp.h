#ifndef ABC_BMP_H
#define ABC_BMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Windows DIB (.BMP) decoder for the bitmaps embedded in the disc's scene
   files.  Checked byte for byte against Pillow (tools/bmp_check.py). */

typedef struct BmpImage {
    int w, h;               /* rows are stored top-down */
    int bpp;                /* source bits per pixel: 1, 4, 8 or 24 */
    bool indexed;           /* 1/4/8 bpp: `index` and `palette` are valid */
    uint8_t *index;         /* w*h palette indices */
    uint8_t *rgb;           /* 24 bpp: w*h*3 bytes, R G B */
    uint8_t palette[256][3];/* R G B; entries past `ncolors` are black */
    int ncolors;            /* palette entries the file declares */
} BmpImage;

/* Decode a BMP file image ("BM" header).  BITMAPINFOHEADER or later
   headers; 1/4/8/24 bpp; BI_RGB, BI_RLE8 and BI_RLE4.  On failure returns
   false and writes the reason to `err`. */
bool bmp_decode(const uint8_t *data, size_t len, BmpImage *out, char *err, size_t errlen);
void bmp_free(BmpImage *img);

/* Locate the BMP inside a Delphi picture property blob.  Three layouts
   occur: a bare "BM" file, "\x07TBitmap" + u32 length + file (TPicture),
   and u32 length + file (TBitmap).  Lengths must match the blob exactly. */
bool bmp_unwrap(const uint8_t *blob, size_t n, const uint8_t **bmp, size_t *len,
                char *err, size_t errlen);

#endif
