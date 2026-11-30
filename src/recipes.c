#include "recipes.h"

#include <stdlib.h>
#include <string.h>

#include "util.h"

/* IGLO photo clip (\AVI\46_2.AVI, the KlAparat button of word 46).

   The disc has no film or photo for IGLO, so the original leaves those TV
   buttons disabled.  This port addition shows a CC BY 3.0 photo (see
   addon/README.md for author and licence) inside the TV border that every
   disc photo still (<word>_2.AVI) shares.

   Recipe, all from the user's disc except the photo:
   1. Decode the first frame of each still in kBorderStills.
   2. The border is what the stills have in common: a pixel belongs to it
      if no still deviates from the per-pixel median by kTolerance or more,
      and the picture area is the 4-connected region of the other pixels
      that contains the centre.  (Measured over all 113 disc stills, the
      border pixels agree within codec noise; 8 stills give the same shape.)
   3. Border pixels come from the first still, picture pixels from
      addon IGLO/igloo.bmp (the Commons photo scaled to 320x240).
   4. Play the result as a silent still for kStillMs. */

static const char *const kBorderStills[] = {
    "\\AVI\\44_2.AVI", "\\AVI\\1_2.AVI", "\\AVI\\2_2.AVI", "\\AVI\\3_2.AVI",
    "\\AVI\\4_2.AVI",  "\\AVI\\5_2.AVI", "\\AVI\\7_2.AVI", "\\AVI\\8_2.AVI",
};
enum { kStillCount = sizeof(kBorderStills) / sizeof(kBorderStills[0]) };
enum { kMinStills = 4 };
enum { kTolerance = 24 };
/* 5 s: the shortest still duration on the disc (21 of 113 stills) and the
   length of the addon clip this recipe replaces. */
enum { kStillMs = 5000 };

static const char kIgloClip[] = "\\AVI\\46_2.AVI";
static const char kIgloPhoto[] = "\\IGLO\\igloo.bmp";

static bool is_iglo(const char *win_path)
{
    return win_path && str_ieq(win_path, kIgloClip);
}

static char *addon_file(const char *addon_root, const char *win_path)
{
    if (!addon_root || !addon_root[0])
        return NULL;
    char *p = resolve_asset(addon_root, win_path);
    if (p && !path_exists(p)) {
        free(p);
        p = NULL;
    }
    return p;
}

bool recipe_has_clip(const char *data_root, const char *addon_root, const char *win_path)
{
    if (!is_iglo(win_path))
        return false;
    char *photo = addon_file(addon_root, kIgloPhoto);
    char *donor = resolve_asset(data_root, kBorderStills[0]);
    bool ok = photo && donor && path_exists(donor);
    free(photo);
    free(donor);
    return ok;
}

static int cmp_u8(const void *a, const void *b)
{
    return (int)*(const unsigned char *)a - (int)*(const unsigned char *)b;
}

/* Fill `frame` (w*h bytes, 1 = border) from the decoded stills. */
static bool border_mask(SDL_Surface **st, int n, int w, int h, unsigned char *frame)
{
    unsigned char *pic = xcalloc((size_t)w * h, 1);
    unsigned char *cons = xmalloc((size_t)w * h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            bool same = true;
            for (int c = 0; c < 3 && same; c++) {
                unsigned char v[kStillCount];
                for (int i = 0; i < n; i++)
                    v[i] = ((const unsigned char *)st[i]->pixels)[y * st[i]->pitch + x * 4 + c];
                unsigned char sorted[kStillCount];
                memcpy(sorted, v, (size_t)n);
                qsort(sorted, (size_t)n, 1, cmp_u8);
                int med = n % 2 ? sorted[n / 2] : (sorted[n / 2 - 1] + sorted[n / 2] + 1) / 2;
                for (int i = 0; i < n && same; i++)
                    same = abs((int)v[i] - med) < kTolerance;
            }
            cons[y * w + x] = same;
        }
    }
    /* Flood the picture area from the centre. */
    int *stack = xmalloc(sizeof(int) * (size_t)w * h);
    int sp = 0, start = (h / 2) * w + w / 2;
    if (cons[start]) {
        free(stack);
        free(cons);
        free(pic);
        return false;
    }
    stack[sp++] = start;
    pic[start] = 1;
    long area = 0;
    while (sp) {
        int p = stack[--sp];
        area++;
        int x = p % w, y = p / w;
        const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k = 0; k < 4; k++) {
            int X = x + nb[k][0], Y = y + nb[k][1];
            if (X < 0 || Y < 0 || X >= w || Y >= h)
                continue;
            int q = Y * w + X;
            if (!pic[q] && !cons[q]) {
                pic[q] = 1;
                stack[sp++] = q;
            }
        }
    }
    for (int i = 0; i < w * h; i++)
        frame[i] = !pic[i];
    free(stack);
    free(cons);
    free(pic);
    /* The picture must dominate; otherwise the stills did not differ enough
       (or are the same file) and the mask is meaningless. */
    return area > (long)w * h / 2;
}

SDL_Surface *recipe_build_still(const char *data_root, const char *addon_root,
                                const char *win_path)
{
    if (!is_iglo(win_path))
        return NULL;
    char *photo_path = addon_file(addon_root, kIgloPhoto);
    if (!photo_path)
        return NULL;
    SDL_Surface *photo_raw = SDL_LoadBMP(photo_path);
    free(photo_path);
    if (!photo_raw) {
        log_warn("recipe IGLO: cannot load %s: %s", kIgloPhoto, SDL_GetError());
        return NULL;
    }

    SDL_Surface *st[kStillCount];
    int n = 0;
    for (int i = 0; i < kStillCount; i++) {
        char *p = resolve_asset(data_root, kBorderStills[i]);
        SDL_Surface *s = path_exists(p) ? video_decode_first_frame(p) : NULL;
        free(p);
        if (!s)
            continue;
        if (n > 0 && (s->w != st[0]->w || s->h != st[0]->h)) {
            SDL_DestroySurface(s);
            continue;
        }
        if (i == 0 || n > 0)
            st[n++] = s; /* the donor (first entry) must decode */
        else
            SDL_DestroySurface(s);
    }
    SDL_Surface *out = NULL;
    if (n < kMinStills) {
        log_warn("recipe IGLO: only %d border stills decoded", n);
        goto done;
    }
    int w = st[0]->w, h = st[0]->h;
    unsigned char *frame = xmalloc((size_t)w * h);
    if (!border_mask(st, n, w, h, frame)) {
        log_warn("recipe IGLO: no common border found");
        free(frame);
        goto done;
    }
    out = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    SDL_Surface *photo = out ? SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32) : NULL;
    if (!photo || !SDL_BlitSurfaceScaled(photo_raw, NULL, photo, NULL, SDL_SCALEMODE_LINEAR)) {
        SDL_DestroySurface(photo);
        SDL_DestroySurface(out);
        out = NULL;
        free(frame);
        goto done;
    }
    for (int y = 0; y < h; y++) {
        uint32_t *o = (uint32_t *)((unsigned char *)out->pixels + y * out->pitch);
        const uint32_t *b = (const uint32_t *)((const unsigned char *)st[0]->pixels + y * st[0]->pitch);
        const uint32_t *f = (const uint32_t *)((const unsigned char *)photo->pixels + y * photo->pitch);
        for (int x = 0; x < w; x++)
            o[x] = frame[y * w + x] ? b[x] : f[x];
    }
    SDL_DestroySurface(photo);
    free(frame);
    if (getenv("ABC_DEBUG"))
        log_info("recipe IGLO: photo in disc border (%d stills)", n);
done:
    for (int i = 0; i < n; i++)
        SDL_DestroySurface(st[i]);
    SDL_DestroySurface(photo_raw);
    return out;
}

VideoPlayer *recipe_open_clip(SDL_Renderer *renderer, const char *data_root,
                              const char *addon_root, const char *win_path)
{
    SDL_Surface *pic = recipe_build_still(data_root, addon_root, win_path);
    if (!pic)
        return NULL;
    VideoPlayer *v = video_open_still(renderer, pic, kStillMs);
    SDL_DestroySurface(pic);
    return v;
}
