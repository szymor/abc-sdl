#include "scene.h"
#include "bmp.h"
#include "clock.h"
#include "fixes.h"
#include "ne.h"
#include "wav.h"
#include "font.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static bool file_exists(const char *path)
{
    return path_exists(path);
}

char *scene_resolve_asset(Scene *s, const char *win_path)
{
    return resolve_asset_fallback(s->data_root, s->addon_root, win_path);
}

/* Cursors are read from the user's ABC.EXE (RT_GROUP_CURSOR resources such
   as PEDZEL) the first time a scene asks for them, converted by the Windows
   AND/XOR rule (ne_cursor_rgba) and drawn into the picture by the port. */
typedef struct {
    char name[16];
    SceneCursor cur;
    bool ok;
} CursorCacheEntry;

static CursorCacheEntry g_cursor_cache[32];
static int g_cursor_cache_n;

static const SceneCursor *cursor_get(Scene *s, const char *name)
{
    for (int i = 0; i < g_cursor_cache_n; i++)
        if (strcasecmp(g_cursor_cache[i].name, name) == 0)
            return g_cursor_cache[i].ok ? &g_cursor_cache[i].cur : NULL;
    if (g_cursor_cache_n >= 32)
        return NULL;
    CursorCacheEntry *e = &g_cursor_cache[g_cursor_cache_n++];
    memset(e, 0, sizeof(*e));
    snprintf(e->name, sizeof(e->name), "%s", name);

    char *exe_path = resolve_asset(s->data_root, "ABC.EXE");
    size_t len = 0;
    unsigned char *exe = path_exists(exe_path) ? read_file(exe_path, &len) : NULL;
    NeCursor c;
    if (!exe) {
        log_warn("cursor %s: cannot read %s", name, exe_path);
    } else if (ne_load_cursor(exe, len, name, &c)) {
        SDL_Surface *surf = SDL_CreateSurface(c.w, c.h, SDL_PIXELFORMAT_RGBA32);
        if (surf) {
            unsigned char *px = xmalloc((size_t)c.w * c.h * 4);
            if (ne_cursor_rgba(&c, px))
                log_warn("cursor %s uses inverted pixels; drawn black", name);
            for (int y = 0; y < c.h; y++)
                memcpy((unsigned char *)surf->pixels + (size_t)y * surf->pitch,
                       px + (size_t)y * c.w * 4, (size_t)c.w * 4);
            free(px);
            e->cur.tex = SDL_CreateTextureFromSurface(s->renderer, surf);
            SDL_DestroySurface(surf);
        }
        if (e->cur.tex) {
            SDL_SetTextureScaleMode(e->cur.tex, SDL_SCALEMODE_NEAREST);
            e->cur.w = c.w;
            e->cur.h = c.h;
            e->cur.hot_x = c.hot_x;
            e->cur.hot_y = c.hot_y;
            e->ok = true;
        }
    }
    free(exe);
    free(exe_path);
    if (e->ok && getenv("ABC_DEBUG"))
        log_info("cursor %s loaded (%dx%d, hotspot %d,%d)", name, e->cur.w, e->cur.h,
                 e->cur.hot_x, e->cur.hot_y);
    return e->ok ? &e->cur : NULL;   /* failures are cached too: reported once */
}

void scene_shutdown_cursors(void)
{
    for (int i = 0; i < g_cursor_cache_n; i++)
        if (g_cursor_cache[i].cur.tex)
            SDL_DestroyTexture(g_cursor_cache[i].cur.tex);
    g_cursor_cache_n = 0;
}

/* TLoadCursors.Loaded (ABC.EXE 1008:3355) loads every name in Kursory with
   LoadCursor into Screen.Cursors[OdNumeru + i].  A component's Cursor
   property selects one of them (crArrow etc. are Windows' own), and
   Windows shows the cursor of the control under the pointer: the brush only
   over the colouring area (HSMalowanka.Cursor = 1).  TLabirynt's
   _KursorObiekt = N is the carried maze letter. */
static const SceneCursor *scene_cursor_num(Scene *s, long long n)
{
    const DfmValue *l = s->cursor_names;
    long long i = n - s->cursor_base;
    if (!l || l->type != DFM_LIST || i < 0 || i >= l->count || l->items[i].type != DFM_STR)
        return NULL;
    return cursor_get(s, l->items[i].s);
}

static void scene_apply_cursor(Scene *s)
{
    s->cursor = NULL;
    s->object_cursor = NULL;
    s->cursor_names = NULL;
    s->cursor_base = 1;
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (c->cls != CC_CURSORS)
            continue;
        s->cursor_names = dfm_prop(c->src, "Kursory.Strings");
        s->cursor_base = (int)dfm_int(c->src, "OdNumeru", 1);
        const DfmValue *l = s->cursor_names;
        for (int k = 0; l && l->type == DFM_LIST && k < l->count; k++)
            scene_cursor_num(s, s->cursor_base + k);   /* load (and log) them now */
    }
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (c->cls == CC_LABIRYNT && c->src)
            s->object_cursor = scene_cursor_num(s, dfm_int(c->src, "_KursorObiekt", 0));
    }
    if (!s->cursor_names) {
        SDL_ShowCursor();
        if (getenv("ABC_DEBUG"))
            log_info("cursor default restored");
    }
}

void scene_render_cursor(Scene *s)
{
    static int shown = -1;
    const SceneCursor *c = NULL;
    if (!s->no_hover && s->mouse_x >= 0 && s->mouse_y >= 0) {
        if (modules_maze_held(s) && s->object_cursor) {
            c = s->object_cursor;
        } else if (s->cursor_names) {
            for (int i = s->ncomps - 1; i >= 0; i--) {
                Comp *k = &s->comps[i];
                bool control = k->cursor_set ||
                               (k->cls >= CC_IMAGE && k->cls <= CC_EKRAN) ||
                               k->cls == CC_LABIRYNT || k->cls == CC_PRZESUN;
                if (!control || !k->visible)
                    continue;   /* non-visual components take no mouse */
                SDL_FRect r;
                comp_rect(s, k, &r);
                if (k->align_client)
                    r = (SDL_FRect){(float)s->origin_x, (float)s->origin_y, ABC_W, ABC_H};
                if ((float)s->mouse_x < r.x || (float)s->mouse_y < r.y ||
                    (float)s->mouse_x >= r.x + r.w || (float)s->mouse_y >= r.y + r.h)
                    continue;
                if (k->cursor_num > 0)
                    c = scene_cursor_num(s, k->cursor_num);
                break;
            }
        }
    }
    /* Windows' own arrow is the system one; custom cursors are drawn into
       the picture. */
    int want = c ? 0 : 1;
    if (want != shown) {
        if (want)
            SDL_ShowCursor();
        else
            SDL_HideCursor();
        shown = want;
    }
    if (!c)
        return;
    SDL_FRect dst = {(float)(s->mouse_x - c->hot_x), (float)(s->mouse_y - c->hot_y),
                     (float)c->w, (float)c->h};
    SDL_RenderTexture(s->renderer, c->tex, NULL, &dst);
}

/* Decode a DFM picture property with the checked decoder (src/bmp.c).
   Logs and returns false on malformed data. */
static bool decode_blob(const DfmValue *v, BmpImage *img)
{
    if (!v || v->type != DFM_BIN)
        return false;
    const uint8_t *p;
    size_t len;
    char err[160];
    if (!bmp_unwrap(v->bin, (size_t)v->bin_len, &p, &len, err, sizeof(err)) ||
        !bmp_decode(p, len, img, err, sizeof(err))) {
        log_warn("bitmap: %s", err);
        return false;
    }
    return true;
}

static SDL_Surface *bmp_surface(DfmValue *v)
{
    BmpImage img;
    if (!decode_blob(v, &img))
        return NULL;
    SDL_Surface *surf = NULL;
    if (img.indexed) {
        surf = SDL_CreateSurface(img.w, img.h, SDL_PIXELFORMAT_INDEX8);
        SDL_Palette *pal = surf ? SDL_CreateSurfacePalette(surf) : NULL;
        if (pal) {
            SDL_Color cols[256];
            for (int i = 0; i < 256; i++)
                cols[i] = (SDL_Color){img.palette[i][0], img.palette[i][1], img.palette[i][2], 255};
            SDL_SetPaletteColors(pal, cols, 0, 256);
            for (int y = 0; y < img.h; y++)
                memcpy((uint8_t *)surf->pixels + (size_t)y * surf->pitch,
                       img.index + (size_t)y * img.w, (size_t)img.w);
        } else if (surf) {
            SDL_DestroySurface(surf);
            surf = NULL;
        }
    } else {
        surf = SDL_CreateSurface(img.w, img.h, SDL_PIXELFORMAT_RGB24);
        if (surf)
            for (int y = 0; y < img.h; y++)
                memcpy((uint8_t *)surf->pixels + (size_t)y * surf->pitch,
                       img.rgb + (size_t)y * img.w * 3, (size_t)img.w * 3);
    }
    bmp_free(&img);
    return surf;
}

/* Bitmaps are drawn opaque: THotSpot.Paint copies a frame with SRCCOPY
   unless _BMPMapGraph/_BMPMapGraphConst give it a mask (ABC.EXE 1018:150a;
   masked drawing is (background AND mask) OR frame, 1018:0ee7).  There is
   no colour key anywhere in the original's drawing. */
static SDL_Texture *texture_from_surface(SDL_Renderer *r, SDL_Surface *surf, int *w, int *h)
{
    SDL_Surface *rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_ARGB8888);
    if (!rgba)
        return NULL;
    *w = rgba->w;
    *h = rgba->h;
    SDL_Texture *tex = SDL_CreateTextureFromSurface(r, rgba);
    SDL_DestroySurface(rgba);
    if (tex)
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    return tex;
}

/* Decode a 1-bpp BMP blob to a byte-per-pixel mask (1 = palette index 1).
   flip=true gives screen/top-down rows; flip=false keeps BMP (bottom-up)
   row order, which is what TLabirynt's entrance coordinates use. */
static unsigned char *mask_from_blob(DfmValue *v, int *w, int *h, bool flip, bool *shape)
{
    *w = *h = 0;
    if (shape)
        *shape = false;
    BmpImage img;
    if (!decode_blob(v, &img))
        return NULL;
    if (img.bpp != 1) {
        bmp_free(&img);
        return NULL;
    }
    int W = img.w, H = img.h;
    unsigned char *mask = xcalloc((size_t)W * (size_t)H, 1);
    int count = 0;
    int minx = W, miny = H, maxx = -1, maxy = -1;
    for (int y = 0; y < H; y++) {
        /* img rows are top-down; flip=false wants the file's bottom-up order. */
        int src_y = flip ? y : H - 1 - y;
        const uint8_t *row = img.index + (size_t)src_y * W;
        for (int x = 0; x < W; x++) {
            /* Black is solid: the original ANDs the mask into the background
               (ABC.EXE 1018:0ee7) and tests Pixels[x,y] = 0 for hits
               (1018:1c47); which palette index holds black varies. */
            const uint8_t *col = img.palette[row[x]];
            if (col[0] + col[1] + col[2] < 384) {
                mask[y * W + x] = 1;
                count++;
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
        }
    }
    bmp_free(&img);
    *w = W;
    *h = H;
    if (shape) {
        double coverage = (double)count / (double)(W * H);
        double bbox = 0;
        if (count)
            bbox = (double)(maxx - minx + 1) * (double)(maxy - miny + 1) / (double)(W * H);
        *shape = (count > 0 && coverage > 0.015 && coverage < 0.85 && bbox < 0.95);
    }
    return mask;
}

static MIX_Audio *wave_blob(DfmValue *v)
{
    if (!v || v->type != DFM_BIN || v->bin_len < 12)
        return NULL;
    WavInfo info;
    char err[160];
    if (!wav_parse(v->bin, (size_t)v->bin_len, &info, err, sizeof(err))) {
        log_warn("embedded WAV: %s", err);
        return NULL;
    }
    return audio_load_mem(v->bin, v->bin_len);
}

static bool named_color(const char *name, uint32_t *out)
{
    static const struct { const char *n; uint32_t c; } map[] = {
        {"clBlack", 0x000000}, {"clMaroon", 0x800000},
        {"clGreen", 0x008000}, {"clOlive", 0x808000},
        {"clNavy", 0x000080}, {"clPurple", 0x800080},
        {"clTeal", 0x008080}, {"clGray", 0x808080},
        {"clSilver", 0xC0C0C0}, {"clRed", 0xFF0000},
        {"clLime", 0x00FF00}, {"clYellow", 0xFFFF00},
        {"clBlue", 0x0000FF}, {"clFuchsia", 0xFF00FF},
        {"clAqua", 0x00FFFF}, {"clWhite", 0xFFFFFF},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (str_ieq(name, map[i].n)) {
            *out = 0xFF000000u | map[i].c;
            return true;
        }
    }
    return false;
}

static CompClass class_of(const char *cls)
{
    if (strcmp(cls, "TImageHotSpot") == 0) return CC_IMAGE;
    if (strcmp(cls, "TZamienBMP") == 0) return CC_ZAMIEN;
    if (strcmp(cls, "TWysunBMP") == 0) return CC_WYSUN;
    if (strcmp(cls, "THotSpot") == 0) return CC_HOTSPOT;
    if (strcmp(cls, "TAnimujBMP") == 0) return CC_ANIM;
    if (strcmp(cls, "TMapowHotSpot") == 0) return CC_MAPOW;
    if (strcmp(cls, "TMapowanie") == 0) return CC_MAPOWANIE;
    if (strcmp(cls, "TTloMapowanie") == 0) return CC_TLO_MAPOWANIE;
    if (strcmp(cls, "TEkran") == 0) return CC_EKRAN;
    if (strcmp(cls, "TSprawdzanie") == 0) return CC_CHECK;
    if (strcmp(cls, "TLoadCursors") == 0) return CC_CURSORS;
    if (strcmp(cls, "TWavePlayer") == 0) return CC_WAVE;
    if (strcmp(cls, "TRandomMediaPlayer") == 0) return CC_MIDI;
    if (strcmp(cls, "TMediaPlayer") == 0) return CC_MEDIA;
    if (strcmp(cls, "TLabirynt") == 0) return CC_LABIRYNT;
    if (strcmp(cls, "TPrzesunBMP") == 0) return CC_PRZESUN;
    if (strcmp(cls, "TTimer") == 0) return CC_TIMER;
    return CC_UNKNOWN;
}

static int collect_count(DfmComponent *c)
{
    int n = 1;
    for (int i = 0; i < c->nchildren; i++)
        n += collect_count(c->children[i]);
    return n;
}

static void collect_fill(DfmComponent *c, Comp *comps, int *idx)
{
    comps[*idx].src = c;
    (*idx)++;
    for (int i = 0; i < c->nchildren; i++)
        collect_fill(c->children[i], comps, idx);
}

/* Skladanka parts are drawn with a 1-bpp silhouette mask: the bitmap
   often has a black/page-coloured surround that must not be painted. */
static void apply_mask_alpha(Scene *s, Comp *c)
{
    if (!c->tex || !c->mask)
        return;
    if (getenv("ABC_DEBUG") && c->mask_mouse && !c->mask_graph)
        log_info("mask alpha on mouse-only %s", c->name);
    DfmValue *bmp = dfm_prop(c->src, "Picture.Data");
    if (!bmp || bmp->type != DFM_BIN)
        bmp = dfm_prop(c->src, "_BMP.Data");
    SDL_Surface *surf = bmp_surface(bmp);
    if (!surf)
        return;
    SDL_Surface *rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(surf);
    if (!rgba)
        return;
    if (rgba->w != c->mask_w || rgba->h != c->mask_h) {
        SDL_DestroySurface(rgba);
        return;
    }
    /* (background AND mask) OR frame (ABC.EXE 1018:0ee7, 1010:1db5): where
       the mask is white the background shows, ORed with the frame's pixel.
       Most frames are black there (plain transparency); for the few that
       are not, the OR is computed against the static background the
       original draws on: the map picture for TMapowanie parts, the scene
       picture under the component otherwise. */
    SDL_Surface *bg = NULL;
    int bx = 0, by = 0;
    const Comp *bgc = NULL;
    for (int i = 0; i < s->ncomps && &s->comps[i] != c; i++)
        if (s->comps[i].cls == CC_IMAGE && s->comps[i].align_client)
            bgc = &s->comps[i];
    bx = c->left;
    by = c->top;
    if (c->cls == CC_MAPOWANIE) {
        /* Parts are relative to the TTloMapowanie, which has no picture of
           its own: it draws them over the scene picture. */
        const Comp *map = scene_find(s, "map");
        if (map) {
            bx += map->left;
            by += map->top;
        }
    }
    /* Crayons slide: their background is not fixed, so their one OR pixel
       (91 crayons on the disc) stays plain transparency. */
    if (c->cls == CC_WYSUN || c->cls == CC_PRZESUN)
        bgc = NULL;
    if (bgc && bgc->src) {
        DfmValue *v = dfm_prop(bgc->src, "Picture.Data");
        if (!v || v->type != DFM_BIN)
            v = dfm_prop(bgc->src, "_BMP.Data");
        SDL_Surface *b0 = bmp_surface(v);
        if (b0) {
            bg = SDL_ConvertSurface(b0, SDL_PIXELFORMAT_ARGB8888);
            SDL_DestroySurface(b0);
        }
    }
    int frames = c->frame_count > 0 ? c->frame_count : 1;
    int fw = rgba->w / frames;
    uint32_t *px = rgba->pixels;
    for (int y = 0; y < rgba->h; y++) {
        for (int x = 0; x < rgba->w; x++) {
            int i = y * rgba->w + x;
            uint32_t *p = &px[y * (rgba->pitch / 4) + x];
            if (c->mask[i])
                continue;
            if (!(*p & 0x00FFFFFFu) || !bg || fw <= 0) {
                *p = 0;
                continue;
            }
            int gx = bx + x % fw, gy = by + y;
            if (gx < 0 || gy < 0 || gx >= bg->w || gy >= bg->h) {
                *p = 0;
                continue;
            }
            uint32_t under = ((uint32_t *)bg->pixels)[gy * (bg->pitch / 4) + gx];
            *p = 0xFF000000u | ((under | *p) & 0x00FFFFFFu);
        }
    }
    if (bg)
        SDL_DestroySurface(bg);
    SDL_Texture *tex = SDL_CreateTextureFromSurface(s->renderer, rgba);
    SDL_DestroySurface(rgba);
    if (!tex)
        return;
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    SDL_DestroyTexture(c->tex);
    c->tex = tex;
}

/* A few word scenes only reference one of the Nsk/Nsm or Nck/Ncm takes.
   Derive the sibling path by swapping the final k/m before the extension. */
static char *alternate_voice_path(const char *path)
{
    if (!path || !*path)
        return NULL;
    const char *dot = strrchr(path, '.');
    if (!dot || dot <= path)
        return NULL;
    const char *letter = dot - 1;
    char alt = 0;
    if (*letter == 'k' || *letter == 'K')
        alt = (*letter == 'k') ? 'm' : 'M';
    else if (*letter == 'm' || *letter == 'M')
        alt = (*letter == 'm') ? 'k' : 'K';
    if (!alt)
        return NULL;
    char *out = xstrdup(path);
    out[letter - path] = alt;
    return out;
}

static void load_comp(Scene *s, Comp *c)
{
    DfmComponent *src = c->src;
    snprintf(c->name, sizeof(c->name), "%s", src->name ? src->name : "");
    c->cls = class_of(src->cls ? src->cls : "");

    c->left = (int)dfm_int(src, "Left", 0);
    c->top = (int)dfm_int(src, "Top", 0);
    c->width = (int)dfm_int(src, "Width", 0);
    c->height = (int)dfm_int(src, "Height", 0);
    c->visible = dfm_bool(src, "Visible", true);
    c->visible0 = c->visible;
    c->enabled = dfm_bool(src, "Enabled", true);
    c->autosize = dfm_bool(src, "_AutoSize", false);
    c->align_client = str_ieq(dfm_str(src, "Align", ""), "alClient");
    DfmValue *cur = dfm_prop(src, "Cursor");
    c->cursor_set = cur != NULL;
    c->cursor_num = cur && cur->type == DFM_INT ? (int)cur->i : 0;
    c->home_left = c->left;
    c->home_top = c->top;

    c->normal = (int)dfm_int(src, "_BMPNumerNormal", 0);
    c->abnormal = (int)dfm_int(src, "_BMPNumerAbnormal", 0);
    c->special = (int)dfm_int(src, "_BMPNumerSpecial", 0);
    c->frame_count = (int)dfm_int(src, "_BMPIlosc", 0);
    if (c->frame_count < 1)
        c->frame_count = 1;
    c->state = ST_NORMAL;

    c->has_color = false;
    c->color = 0;
    {
        DfmValue *cv = dfm_prop(src, "Color");
        if (cv && cv->type == DFM_STR) {
            uint32_t col;
            if (named_color(cv->s, &col)) {
                c->has_color = true;
                c->color = col;
            }
        } else if (cv && (cv->type == DFM_INT || cv->type == DFM_FLOAT)) {
            uint32_t v = (uint32_t)dfm_int(src, "Color", 0);
            /* TColor is 0x00BBGGRR. */
            c->has_color = true;
            c->color = 0xFF000000u | ((v & 0xFF) << 16) |
                       (((v >> 8) & 0xFF) << 8) | ((v >> 16) & 0xFF);
        }
    }

    c->modal_set = false;
    {
        DfmValue *mv = dfm_prop(src, "_ModalResult");
        if (mv && mv->type == DFM_INT && mv->i != 0) {
            c->modal_set = true;
            c->modal_result = (int)mv->i;
        }
    }
    c->auto_click_exit = dfm_bool(src, "_AutoClickExit", false);
    c->click_to_abnormal = dfm_has(dfm_prop(src, "_AutoClickChange"), "toAbnormal");
    c->click_to_normal = dfm_has(dfm_prop(src, "_AutoClickChange"), "toNormal");
    c->move_to_abnormal = dfm_has(dfm_prop(src, "_AutoMoveChange"), "toAbnormal");
    c->move_to_normal = dfm_has(dfm_prop(src, "_AutoMoveChange"), "toNormal");
    c->autoplay_normal = dfm_has(dfm_prop(src, "_WaveAutoPlay"), "fromNormal");
    c->autoplay_abnormal = dfm_has(dfm_prop(src, "_WaveAutoPlay"), "fromAbnormal");
    c->wave_stop = dfm_bool(src, "_WaveStop", false);
    c->wave_auto_click = dfm_bool(src, "_WaveAutoClick", false);
    c->mask_mouse = dfm_bool(src, "_BMPMapMouse", false) || dfm_bool(src, "_BMPMapMouseConst", false);
    c->mask_graph = dfm_bool(src, "_BMPMapGraph", false) || dfm_bool(src, "_BMPMapGraphConst", false);

    const char *cf = dfm_str(src, "_WaveClickFile", NULL);
    const char *cf2 = dfm_str(src, "_WaveClickFile2", NULL);
    if (cf) snprintf(c->click_file, sizeof(c->click_file), "%s", cf);
    if (cf2) snprintf(c->click_file2, sizeof(c->click_file2), "%s", cf2);

    /* Bitmap (background or sprite). */
    DfmValue *bmp = dfm_prop(src, "Picture.Data");
    if (!bmp || bmp->type != DFM_BIN)
        bmp = dfm_prop(src, "_BMP.Data");
    SDL_Surface *surf = bmp_surface(bmp);
    if (surf) {
        int tw = 0, th = 0;
        c->tex = texture_from_surface(s->renderer, surf, &tw, &th);
        SDL_DestroySurface(surf);
        if (c->tex) {
            c->tex_w = tw;
            c->tex_h = th;
            c->frame_w = (c->frame_count > 0) ? tw / c->frame_count : tw;
            if (c->frame_w <= 0)
                c->frame_w = tw;
            c->frame_h = th;
            if (c->align_client && getenv("ABC_DEBUG"))
                fprintf(stderr, "align %s native %dx%d\n", c->name,
                        c->frame_w, c->frame_h);
        }
    }

    /* Masks. */
    DfmValue *maskv = dfm_prop(src, "_BMPMap.Data");
    if (!maskv)
        maskv = dfm_prop(src, "_BMPMapConst.Data");
    if (maskv) {
        bool shape = false;
        c->mask = mask_from_blob(maskv, &c->mask_w, &c->mask_h, true, &shape);
        c->mask_shape = shape;
    }
    /* A mouse-only mask defines the clickable silhouette; it must not key
       the sprite itself.  Letter-playground objects therefore replace their
       baked artwork with the complete hover patch. */
    if (c->cls == CC_MAPOWANIE || c->cls == CC_PRZESUN ||
        c->cls == CC_WYSUN || c->cls == CC_LABIRYNT || (c->mask_graph && c->mask_shape))
        apply_mask_alpha(s, c);

    /* Embedded WAVs. */
    c->wav_normal = wave_blob(dfm_prop(src, "_WaveNormal.Data"));
    c->wav_abnormal = wave_blob(dfm_prop(src, "_WaveAbnormal.Data"));
    if (c->cls == CC_WAVE) {
        MIX_Audio *w = wave_blob(dfm_prop(src, "Wave.Data"));
        if (w) {
            if (c->wav_normal)
                audio_free_mem(c->wav_normal);
            c->wav_normal = w;
        }
    }

    /* Click sounds from WAV/. Resolve lazily but check existence. */
    if (c->click_file[0]) {
        char *p = scene_resolve_asset(s, c->click_file);
        if (file_exists(p))
            c->wav_click = audio_load_file(p);
        free(p);
    }
    if (c->click_file2[0]) {
        char *p = scene_resolve_asset(s, c->click_file2);
        if (file_exists(p))
            c->wav_click2 = audio_load_file(p);
        free(p);
    }
    if (s->module == 3 &&
        (str_ieq(c->name, "sylaby") || str_ieq(c->name, "rzecz"))) {
        bool missing_one = (c->wav_click && !c->wav_click2) ||
                           (!c->wav_click && c->wav_click2);
        /* A few scenes (notably JAMNIK) name the same take twice instead of
           referencing both the K and M recordings. */
        bool duplicate = c->click_file[0] && c->click_file2[0] &&
                         str_ieq(c->click_file, c->click_file2);
        /* Port fix FIX_DUPLICATE_TAKE (data): JAMNIK names one take twice and
           a few words name only one; load the K/M sibling as the other. */
        if ((missing_one || duplicate) && fix_on(FIX_DUPLICATE_TAKE)) {
            const char *known = missing_one
                                    ? (c->wav_click ? c->click_file : c->click_file2)
                                    : c->click_file;
            char *alt = alternate_voice_path(known);
            if (alt) {
                char *p = scene_resolve_asset(s, alt);
                if (file_exists(p)) {
                    MIX_Audio *a = audio_load_file(p);
                    if (a) {
                        if (missing_one) {
                            if (!c->wav_click)
                                c->wav_click = a;
                            else
                                c->wav_click2 = a;
                        } else {
                            /* Keep the referenced take as the second one and
                               use the derived sibling as the first, matching
                               the K/M order of other word scenes. */
                            snprintf(c->click_file, sizeof(c->click_file),
                                     "%s", alt);
                            c->wav_click = a;
                            if (getenv("ABC_DEBUG"))
                                fprintf(stderr, "word voice %s duplicate -> %s\n",
                                        c->name, alt);
                        }
                    }
                }
                free(p);
                free(alt);
            }
        }
    }

    if (c->cls == CC_ANIM) {
        c->is_anim = true;
        c->interval = (int)dfm_int(src, "Interval", 500);
        if (c->interval < 20)
            c->interval = 20;
        c->loop_anim = dfm_bool(src, "_Loop", false);
        DfmValue *kl = dfm_prop(src, "_Klatki.Strings");
        if (kl && kl->type == DFM_LIST) {
            for (int i = 0; i < kl->count && c->nklatki < 63; i++) {
                if (kl->items[i].type == DFM_STR)
                    c->klatki[c->nklatki++] = atoi(kl->items[i].s);
            }
        }
        if (c->nklatki == 0) {
            c->klatki[0] = 1;
            c->klatki[1] = 0;
            c->nklatki = 2;
        }
    }

    if (c->cls == CC_WYSUN) {
        int visible = (int)dfm_int(src, "_DoKiedyWsowac", 46);
        if (visible < 1)
            visible = 46;
        /* Hidden state leaves the sharpened tip visible: slide the crayon
           down by all but `_DoKiedyWsowac` pixels. */
        c->slide_max = c->height - visible;
        if (c->slide_max < 1)
            c->slide_max = 46;
        c->interval = (int)dfm_int(src, "_TimerInterval", 1);
        c->slide_speed = (int)dfm_int(src, "_Skok", 20);
        if (c->slide_speed < 1)
            c->slide_speed = 20;
        c->slide = (float)c->slide_max;
    }

    if (c->cls == CC_LABIRYNT) {
        c->max_speed = (int)dfm_int(src, "_MaxPredkosc", 20);
        c->entry_x = (int)dfm_int(src, "wejscieX", 17);
        c->entry_y = (int)dfm_int(src, "wejscieY", 299);
        DfmValue *col = dfm_prop(src, "_BMPMapConst.Data");
        if (col) {
            bool shape = false;
            /* Maze collision maps are indexed top-down, matching wejscieX/Y
               and the visible maze coordinates. */
            c->collision = mask_from_blob(col, &c->col_w, &c->col_h, true, &shape);
        }
    }

    if (c->cls == CC_PRZESUN) {
        /* TPrzesunBMP published fields (RTTI, ABC.EXE): _OblOdPoczatku
           +0x382, _OblOdBrzegu +0x384, _OblOdleglosc +0x386, _OblDlugosc
           +0x388, _OblGrubosc +0x38a, _OblIlosc +0x38c, _MarginesX +0x372,
           _MaxXSpeed +0x376, _TimerInterval +0x37b. */
        c->obl_start = (int)dfm_int(src, "_OblOdPoczatku", 0);
        c->obl_edge = (int)dfm_int(src, "_OblOdBrzegu", 0);
        c->obl_gap = (int)dfm_int(src, "_OblOdleglosc", 0);
        c->obl_len = (int)dfm_int(src, "_OblDlugosc", 0);
        c->obl_thick = (int)dfm_int(src, "_OblGrubosc", 0);
        c->obl_count = (int)dfm_int(src, "_OblIlosc", 0);
        c->margin_x = (int)dfm_int(src, "_MarginesX", 0);
        c->max_x_speed = (int)dfm_int(src, "_MaxXSpeed", 0);
        c->timer_interval = (int)dfm_int(src, "_TimerInterval", 1);
        c->obl_ntargets = 0;
        DfmValue *t = dfm_prop(src, "_OblModalResult.Strings");
        if (t && t->type == DFM_LIST)
            for (int i = 0; i < t->count && c->obl_ntargets < 64; i++)
                c->obl_targets[c->obl_ntargets++] =
                    t->items[i].type == DFM_STR ? atoi(t->items[i].s) : 0;
        if (getenv("ABC_DEBUG"))
            fprintf(stderr, "train obl start=%d edge=%d gap=%d len=%d thick=%d count=%d targets=%d\n",
                    c->obl_start, c->obl_edge, c->obl_gap, c->obl_len, c->obl_thick,
                    c->obl_count, c->obl_ntargets);
    }
}

/* Find a component by name in a parsed DFM tree. */
static const DfmComponent *dfm_find_named(const DfmComponent *c, const char *name)
{
    if (c->name && str_ieq(c->name, name))
        return c;
    for (int i = 0; i < c->nchildren; i++) {
        const DfmComponent *f = dfm_find_named(c->children[i], name);
        if (f)
            return f;
    }
    return NULL;
}

/* IGLO hover cue: the embedded _WaveAbnormal of the IGLO word-screen object
   (scene 3046, component "rzecz"), read from the user's disc. */
static MIX_Audio *load_iglo_hover_wave(const char *data_root)
{
    MIX_Audio *a = NULL;
    char *path = resolve_asset(data_root, "frm/3046.FRM");
    size_t len = 0;
    unsigned char *buf = path_exists(path) ? read_file(path, &len) : NULL;
    if (buf) {
        int n = 0;
        DfmComponent **recs = dfm_parse(buf, len, &n);
        for (int i = 0; recs && i < n && !a; i++) {
            const DfmComponent *c = dfm_find_named(recs[i], "rzecz");
            if (c)
                a = wave_blob(dfm_prop(c, "_WaveAbnormal.Data"));
        }
        dfm_free(recs, n);
        free(buf);
    }
    free(path);
    return a;
}

/* IGLO hover art, rebuilt from the user's disc.

   The owner made the original addon art by hand in GIMP: the hover picture
   of the IGLO word-screen object (3046 / rzecz, a block-wall igloo) scaled
   down and pasted over the igloo baked into the I letter playground (2009),
   in that scene's palette, with a needle overlaid on top.  This
   recipe repeats those steps on the user's own data:

   1. Block shape: the rzecz picture outside its thick black outline is
      3046 background.  Pixels reachable from the picture border without
      crossing a dark pixel (R+G+B < kIgloDark) are background; the rest is
      the block.
   2. The block is scaled (nearest neighbour) to kIgloW x kIgloH and placed
      at kIgloX,kIgloY inside the 187x115 hotspot, over the 2009 Tlo
      pixels.  Size and offset were fitted to the owner's edit.
   3. Each pasted colour is replaced by the nearest entry of the 2009 Tlo
      palette, as GIMP does when pasting into an indexed image (checked: the
      most common colour pairs of the edit are exactly these mappings).
   4. The needle goes back on top.  As in the
      owner's edit, the needle sprite of the IGŁA word screen (3047 tlo) is
      overlaid on the I scene's needle, so its edges meet that needle where
      it leaves the hotspot.  Both needles are straight and tapered; the I
      scene's needle runs from its tip kNeedleTip to the outline pixels
      kNeedleBaseL/kNeedleBaseR on the hotspot's last row (measured from 2009
      Tlo).  Each pixel inside that shape takes the IGŁA pixel at the same
      relative place: rows kIglaRow0..kIglaRow1 of the IGŁA shaft (tip end
      to eye end), and the same fraction of the row's width between the needle's
      black outlines (mirrored, since the IGŁA needle leans the other way).
      The IGŁA row spans are measured at run time from the outline pixels
      (igla_row_span), so every sample is a needle pixel and nothing of the
      background behind either needle can show.

   The result matches the removed addon BMP in about 61% of pixels; the rest
   differ along outlines, where GIMP interpolated while scaling. */
enum { kIgloLeft = 148, kIgloTop = 48, kIgloPatchW = 187, kIgloPatchH = 115 };
enum { kIgloX = 7, kIgloY = -1, kIgloW = 170, kIgloH = 115 };
enum { kIgloDark = 200 };
/* I scene needle (2009 Tlo coordinates): tip, and its outline pixels on the
   hotspot's last row. */
enum { kNeedleTipX = 231, kNeedleTipY = 52 };
enum { kNeedleBaseY = kIgloTop + kIgloPatchH - 1, kNeedleBaseL = 180, kNeedleBaseR = 188 };
/* IGŁA needle (3047 tlo): the shaft rows that lie over plain snow, down to
   just above the eye (higher up, its outline blends with the mountain behind
   it), and a point on its axis per row (x = kIglaAxisA * y + kIglaAxisB, from
   the outline pixels of rows 92..172). */
enum { kIglaRow0 = 116, kIglaRow1 = 172 };
enum { kIglaLight = 400, kIglaOutline = 300 };
static const float kIglaAxisA = 0.9673f, kIglaAxisB = -69.74f;

static const DfmComponent *load_frm_component(const char *data_root, const char *frm,
                                              const char *name, DfmComponent ***recs_out,
                                              int *n_out, unsigned char **buf_out)
{
    *recs_out = NULL;
    *n_out = 0;
    *buf_out = NULL;
    char *path = resolve_asset(data_root, frm);
    size_t len = 0;
    unsigned char *buf = path_exists(path) ? read_file(path, &len) : NULL;
    free(path);
    if (!buf)
        return NULL;
    int n = 0;
    DfmComponent **recs = dfm_parse(buf, len, &n);
    const DfmComponent *found = NULL;
    for (int i = 0; recs && i < n && !found; i++)
        found = dfm_find_named(recs[i], name);
    *recs_out = recs;
    *n_out = n;
    *buf_out = buf;
    return found;
}

static SDL_Surface *comp_bitmap(const DfmComponent *c, const char *prop)
{
    return c ? bmp_surface(dfm_prop((DfmComponent *)c, prop)) : NULL;
}

static uint32_t nearest_palette(const SDL_Palette *pal, uint8_t r, uint8_t g, uint8_t b)
{
    int best = 0;
    long bd = -1;
    for (int i = 0; i < pal->ncolors; i++) {
        long dr = (long)pal->colors[i].r - r, dg = (long)pal->colors[i].g - g,
             db = (long)pal->colors[i].b - b;
        long d = dr * dr + dg * dg + db * db;
        if (bd < 0 || d < bd) {
            bd = d;
            best = i;
        }
    }
    const SDL_Color *c = &pal->colors[best];
    return 0xFF000000u | ((uint32_t)c->r << 16) | ((uint32_t)c->g << 8) | c->b;
}

static uint32_t px_at(const SDL_Surface *s, int x, int y)
{
    return ((const uint32_t *)((const unsigned char *)s->pixels + y * s->pitch))[x];
}

static bool iglo_dark(const SDL_Surface *s, int x, int y)
{
    uint32_t p = px_at(s, x, y);
    return (int)((p >> 16) & 255) + (int)((p >> 8) & 255) + (int)(p & 255) < kIgloDark;
}

/* Block mask of the rzecz picture (1 = block), see step 1. */
static unsigned char *iglo_block_mask(const SDL_Surface *rz)
{
    int w = rz->w, h = rz->h, total = w * h;
    unsigned char *out = xcalloc((size_t)total, 1); /* 1 = background */
    int *stack = xmalloc(sizeof(int) * (size_t)total);
    int sp = 0;
#define IGLO_DARK(X, Y) iglo_dark(rz, (X), (Y))
    for (int x = 0; x < w; x++)
        for (int k = 0; k < 2; k++) {
            int y = k ? h - 1 : 0;
            if (!out[y * w + x] && !IGLO_DARK(x, y)) { out[y * w + x] = 1; stack[sp++] = y * w + x; }
        }
    for (int y = 0; y < h; y++)
        for (int k = 0; k < 2; k++) {
            int x = k ? w - 1 : 0;
            if (!out[y * w + x] && !IGLO_DARK(x, y)) { out[y * w + x] = 1; stack[sp++] = y * w + x; }
        }
    while (sp) {
        int p = stack[--sp], x = p % w, y = p / w;
        const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k = 0; k < 4; k++) {
            int X = x + nb[k][0], Y = y + nb[k][1];
            if (X < 0 || Y < 0 || X >= w || Y >= h || out[Y * w + X] || IGLO_DARK(X, Y))
                continue;
            out[Y * w + X] = 1;
            stack[sp++] = Y * w + X;
        }
    }
#undef IGLO_DARK
    free(stack);
    for (int i = 0; i < total; i++)
        out[i] = !out[i];
    return out;
}

static int px_sum(const SDL_Surface *s, int x, int y)
{
    uint32_t p = px_at(s, x, y);
    return (int)((p >> 16) & 255) + (int)((p >> 8) & 255) + (int)(p & 255);
}

/* Span [l, r] of the IGŁA needle on row y.  From a light pixel near the axis
   walk out to the first outline pixel (R+G+B < kIglaOutline) on each side,
   then through at most two more dark pixels (R+G+B < kIgloDark): the
   outline is up to three pixels thick, and stopping there keeps the
   mountain behind the needle out of the span. */
static bool igla_row_span(const SDL_Surface *t, int y, int *l, int *r)
{
    int c = (int)lroundf(kIglaAxisA * (float)y + kIglaAxisB);
    int seed = -1;
    for (int d = 0; d <= 3 && seed < 0; d++) {
        if (c + d >= 0 && c + d < t->w && px_sum(t, c + d, y) >= kIglaLight)
            seed = c + d;
        else if (c - d >= 0 && c - d < t->w && px_sum(t, c - d, y) >= kIglaLight)
            seed = c - d;
    }
    if (seed < 0)
        return false;
    int edge[2];
    for (int k = 0; k < 2; k++) {
        int step = k ? 1 : -1, x = seed, n = 0;
        while (n < 12 && x + step >= 0 && x + step < t->w && px_sum(t, x, y) >= kIglaOutline) {
            x += step;
            n++;
        }
        if (px_sum(t, x, y) >= kIglaOutline)
            return false;
        for (int m = 0; m < 2 && x + step >= 0 && x + step < t->w &&
                        px_sum(t, x + step, y) < kIgloDark; m++)
            x += step;
        edge[k] = x;
    }
    *l = edge[0];
    *r = edge[1];
    return *r - *l <= 24;
}

static SDL_Surface *build_iglo_hover(Scene *s, const char *data_root)
{
    Comp *tlo_c = scene_find(s, "Tlo");
    if (!tlo_c || !tlo_c->src)
        return NULL;
    DfmComponent **recs = NULL, **recs2 = NULL;
    int nrecs = 0, nrecs2 = 0;
    unsigned char *buf = NULL, *buf2 = NULL;
    const DfmComponent *rz_c = load_frm_component(data_root, "frm/3046.FRM", "rzecz",
                                                  &recs, &nrecs, &buf);
    const DfmComponent *ig_c = load_frm_component(data_root, "frm/3047.FRM", "tlo",
                                                  &recs2, &nrecs2, &buf2);
    SDL_Surface *rz8 = comp_bitmap(rz_c, "_BMP.Data");
    SDL_Surface *ig8 = comp_bitmap(ig_c, "Picture.Data");
    SDL_Surface *tlo8 = comp_bitmap(tlo_c->src, "Picture.Data");
    dfm_free(recs, nrecs);
    dfm_free(recs2, nrecs2);
    free(buf);
    free(buf2);
    SDL_Surface *rz = rz8 ? SDL_ConvertSurface(rz8, SDL_PIXELFORMAT_ARGB8888) : NULL;
    SDL_Surface *ig = ig8 ? SDL_ConvertSurface(ig8, SDL_PIXELFORMAT_ARGB8888) : NULL;
    SDL_Surface *tlo = tlo8 ? SDL_ConvertSurface(tlo8, SDL_PIXELFORMAT_ARGB8888) : NULL;
    SDL_Palette *pal = tlo8 ? SDL_GetSurfacePalette(tlo8) : NULL;
    SDL_Surface *out = NULL;
    int span_l[kIglaRow1 - kIglaRow0 + 1], span_r[kIglaRow1 - kIglaRow0 + 1];
    if (!rz || !ig || !tlo || !pal || tlo->w < kIgloLeft + kIgloPatchW ||
        tlo->h < kIgloTop + kIgloPatchH || ig->h <= kIglaRow1)
        goto done;
    for (int y = kIglaRow0; y <= kIglaRow1; y++)
        if (!igla_row_span(ig, y, &span_l[y - kIglaRow0], &span_r[y - kIglaRow0])) {
            log_warn("IGLO hover: IGŁA needle not found on row %d", y);
            goto done;
        }

    out = SDL_CreateSurface(kIgloPatchW, kIgloPatchH, SDL_PIXELFORMAT_ARGB8888);
    if (!out)
        goto done;
    unsigned char *block = iglo_block_mask(rz);
    for (int y = 0; y < kIgloPatchH; y++) {
        uint32_t *o = (uint32_t *)((unsigned char *)out->pixels + y * out->pitch);
        for (int x = 0; x < kIgloPatchW; x++) {
            o[x] = px_at(tlo, kIgloLeft + x, kIgloTop + y);
            int sx = x - kIgloX, sy = y - kIgloY;
            if (sx < 0 || sy < 0 || sx >= kIgloW || sy >= kIgloH)
                continue;
            int vx = sx * rz->w / kIgloW, vy = sy * rz->h / kIgloH;
            if (!block[vy * rz->w + vx])
                continue;
            uint32_t p = px_at(rz, vx, vy);
            o[x] = nearest_palette(pal, (p >> 16) & 255, (p >> 8) & 255, p & 255);
        }
    }
    free(block);

    /* Step 4: the IGŁA needle over the I scene's needle. */
    for (int Y = kNeedleTipY; Y <= kNeedleBaseY; Y++) {
        float f = (float)(Y - kNeedleTipY) / (float)(kNeedleBaseY - kNeedleTipY);
        float xl = (float)kNeedleTipX + f * (float)(kNeedleBaseL - kNeedleTipX);
        float xr = (float)kNeedleTipX + f * (float)(kNeedleBaseR - kNeedleTipX);
        int x0 = (int)lroundf(xl), x1 = (int)lroundf(xr);
        int iy = kIglaRow0 + (int)lroundf(f * (float)(kIglaRow1 - kIglaRow0));
        int l = span_l[iy - kIglaRow0], r = span_r[iy - kIglaRow0];
        uint32_t *o = (uint32_t *)((unsigned char *)out->pixels + (Y - kIgloTop) * out->pitch);
        for (int X = x0; X <= x1; X++) {
            if (X < kIgloLeft || X >= kIgloLeft + kIgloPatchW)
                continue;
            /* Mirrored: the I needle's left edge is the IGŁA needle's right.
               The end pixels of the row are always the outline, so both
               outlines stay unbroken where the needle narrows to the tip;
               inner pixels take the middle of their share of the IGŁA row. */
            int m = x1 - x0 + 1, n = r - l + 1, k = x1 - X;
            int ix = k == 0 ? l : k == m - 1 ? r : l + (int)(((float)k + 0.5f) * (float)n / (float)m);
            uint32_t p = px_at(ig, ix, iy);
            o[X - kIgloLeft] = nearest_palette(pal, (p >> 16) & 255, (p >> 8) & 255, p & 255);
        }
    }
done:
    SDL_DestroySurface(rz);
    SDL_DestroySurface(ig);
    SDL_DestroySurface(tlo);
    SDL_DestroySurface(rz8);
    SDL_DestroySurface(ig8);
    SDL_DestroySurface(tlo8);
    return out;
}

/* Port fix (IGLO reachable): a hotspot over the igloo baked into the I letter
   playground (2009) that opens IGLO (3046).  Hovering shows the art rebuilt
   by build_iglo_hover and plays the IGLO object's cue; if the art can't be
   built from the user's data the hotspot stays invisible. */
static void add_iglo_hotspot(Scene *s, const char *data_root)
{
    SDL_Surface *art = build_iglo_hover(s, data_root);
    SDL_Texture *tex = art ? SDL_CreateTextureFromSurface(s->renderer, art) : NULL;
    SDL_DestroySurface(art);

    s->comps = xrealloc(s->comps, (size_t)(s->ncomps + 1) * sizeof(Comp));
    Comp *c = &s->comps[s->ncomps++];
    memset(c, 0, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "IGLO");
    c->cls = CC_ZAMIEN;
    c->left = c->home_left = kIgloLeft;
    c->top = c->home_top = kIgloTop;
    c->width = kIgloPatchW;
    c->height = kIgloPatchH;
    c->visible = c->visible0 = true;
    c->enabled = true;
    c->normal = -2;
    c->abnormal = tex ? 1 : -2;
    c->state = ST_NORMAL;
    c->move_to_normal = true;
    c->move_to_abnormal = true;
    c->modal_set = true;
    c->modal_result = 3046;
    c->auto_click_exit = true;
    c->src = NULL;
    if (tex) {
        c->tex = tex;
        c->tex_w = c->frame_w = kIgloPatchW;
        c->tex_h = c->frame_h = kIgloPatchH;
        c->frame_count = 1;
    }

    c->wav_abnormal = load_iglo_hover_wave(data_root);
    c->autoplay_abnormal = (c->wav_abnormal != NULL);

    if (getenv("ABC_DEBUG"))
        log_info("IGLO hotspot at %d,%d (%dx%d, art=%s, sound=%s)", kIgloLeft, kIgloTop,
                 kIgloPatchW, kIgloPatchH, tex ? "rebuilt" : "none",
                 c->wav_abnormal ? "3046/rzecz" : "none");
}

static void set_arrow_click_sound(Scene *s, Comp *c, const char *win_path)
{
    snprintf(c->click_file, sizeof(c->click_file), "%s", win_path);
    char *p = scene_resolve_asset(s, win_path);
    c->wav_click = file_exists(p) ? audio_load_file(p) : NULL;
    free(p);
    if (getenv("ABC_DEBUG"))
        log_info("arrow %s click sound -> %s", c->name, win_path);
}

Scene *scene_load(SDL_Renderer *r, const char *data_root, const char *addon_root, int id)
{
    char rel[64];
    snprintf(rel, sizeof(rel), "frm/%d.FRM", id);
    char *path = resolve_asset_fallback(data_root, addon_root, rel);
    size_t len = 0;
    unsigned char *data = read_file(path, &len);
    if (!data) {
        log_error("scene %d: cannot read %s", id, path);
        free(path);
        return NULL;
    }
    free(path);

    int nroots = 0;
    DfmComponent **roots = dfm_parse(data, len, &nroots);
    if (nroots == 0) {
        log_error("scene %d: no DFM records", id);
        free(data);
        dfm_free(roots, nroots);
        return NULL;
    }

    Scene *s = xcalloc(1, sizeof(*s));
    s->renderer = r;
    s->id = id;
    s->module = id / 1000;
    snprintf(s->data_root, sizeof(s->data_root), "%s", data_root);
    if (addon_root)
        snprintf(s->addon_root, sizeof(s->addon_root), "%s", addon_root);
    s->roots = roots;
    s->nroots = nroots;
    s->return_id = 3000 + (id % 1000);
    s->complete_delay_ms = 1600;
    s->request_id = -1;
    s->sel_color = 0;
    s->selected_idx = -1;
    s->drag_idx = -1;

    int total = 0;
    for (int i = 0; i < nroots; i++)
        total += collect_count(roots[i]);
    s->comps = xcalloc((size_t)total, sizeof(Comp));
    int idx = 0;
    for (int i = 0; i < nroots; i++)
        collect_fill(roots[i], s->comps, &idx);
    s->ncomps = idx;

    if (s->module == 0) {
        s->origin_x = (ABC_W - 482) / 2;
        s->origin_y = (ABC_H - 476) / 2;
    }
    if (getenv("ABC_DEBUG"))
        fprintf(stderr, "scene %d origin %d,%d\n", id, s->origin_x, s->origin_y);

    s->now = clock_ms();
    s->start_time = s->now;
    for (int i = 0; i < s->ncomps; i++)
        load_comp(s, &s->comps[i]);

    /* Port fix FIX_YETI_ARROWS (off-state from data, abc-re 02-content-model):
       YETI is the only Y word (scene 3135), but its two word arrows point
       back at 3135 itself, and the six unused Y hotspots in 2023 fall back
       to unrelated A words.  The fix makes those controls inactive. */
    if (id == 3135 && fix_on(FIX_YETI_ARROWS)) {
        /* YETI is the only Y word.  The shipped data points both word arrows
           back at 3135, so they are dead controls; keep them inactive rather
           than inventing a destination.  Their artwork stays in tlo. */
        Comp *l = scene_find(s, "browWyrL");
        Comp *rt = scene_find(s, "browWyrP");
        if (l) {
            l->visible = l->visible0 = false;
            l->modal_set = false;
            l->auto_click_exit = false;
            l->hover_lock = true;
        }
        if (rt) {
            rt->visible = rt->visible0 = false;
            rt->modal_set = false;
            rt->auto_click_exit = false;
            rt->hover_lock = true;
        }
        if (getenv("ABC_DEBUG"))
            log_info("YETI word arrows disabled");
    } else if (id == 2023 && fix_on(FIX_YETI_ARROWS)) {
        for (int i = 2; i <= 7; i++) {
            char nm[8];
            snprintf(nm, sizeof(nm), "Z%d", i);
            Comp *c = scene_find(s, nm);
            if (!c)
                continue;
            c->visible = false;
            c->visible0 = false;
            c->modal_set = false;
            c->auto_click_exit = false;
            c->hover_lock = true;
        }
    }

    /* Port fix FIX_IGLO (off-state from data, abc-re appendix-words): the
       shipped data leaves IGLO (3046) outside the I arrow cycle because 3047
       points left at 3050 and 3050 points right back at 3047.  Link the cycle
       through IGLO; its word screen and game are complete. */
    if (id == 3047 && fix_on(FIX_IGLO)) {
        Comp *l = scene_find(s, "browWyrL");
        if (l) {
            l->modal_set = true;
            l->modal_result = 3046;
            set_arrow_click_sound(s, l, "\\WAV\\46cm.WAV");
        }
    } else if (id == 3050 && fix_on(FIX_IGLO)) {
        Comp *rt = scene_find(s, "browWyrP");
        if (rt) {
            rt->modal_set = true;
            rt->modal_result = 3046;
            set_arrow_click_sound(s, rt, "\\WAV\\46ck.WAV");
        }
    }

    modules_setup(s, data_root);

    if (id == 2009 && fix_on(FIX_IGLO))
        add_iglo_hotspot(s, data_root);

    scene_apply_cursor(s);

    /* The original introduces an activity with its spoken instruction; the
       HELP pencil replays the same cue.  The per-scene cue lives on kHelp's
       _WaveClickFile (WAV/01.WAV, 02.WAV, …). */
    if (s->module >= 10 && s->module <= 18) {
        Comp *help = scene_find(s, "kHelp");
        if (getenv("ABC_DEBUG"))
            fprintf(stderr, "entry help %d: %s\n", s->id,
                    (help && help->wav_click) ? "audio" : "silent");
        if (help && help->wav_click)
            audio_play(help->wav_click, 1.0f);
    }
    if (getenv("ABC_DEBUG")) {
        for (int i = 0; i < s->ncomps; i++) {
            Comp *c = &s->comps[i];
            log_info("  comp %-12s cls=%d rect=%d,%d %dx%d vis=%d "
                     "normal=%d abnormal=%d special=%d",
                     c->name, (int)c->cls, c->left, c->top, c->width, c->height,
                     (int)c->visible, c->normal, c->abnormal, c->special);
        }
    }
    free(data);
    log_info("scene %d loaded (%d components)", id, s->ncomps);
    return s;
}

static void comp_unload(Comp *c)
{
    if (c->tex)
        SDL_DestroyTexture(c->tex);
    free(c->mask);
    free(c->collision);
    if (c->wav_normal) audio_free_mem(c->wav_normal);
    if (c->wav_abnormal) audio_free_mem(c->wav_abnormal);
    /* wav_click / wav_click2 are owned by the audio cache. */
}

void scene_free(Scene *s)
{
    if (!s)
        return;
    modules_save_train_scroll(s);
    /* Do not let one-shots (word pronunciation, help, video sound) leak into
       the next scene.  MIDI music is managed separately.  Word arrows and
       letter-playground objects are explicit exceptions: their WAV belongs to
       the target word and must survive the immediate scene change. */
    if (s->keep_audio_on_leave) {
        if (getenv("ABC_DEBUG")) {
            const char *what = s->module == 0 ? "splash" :
                               s->module == 2 ? "letter-object" :
                               s->module == 3 ? "word-arrow" : "click";
            log_info("keeping %s audio across scene %d ->", what, s->id);
        }
    } else {
        audio_stop_all();
    }
    for (int i = 0; i < s->ncomps; i++)
        comp_unload(&s->comps[i]);
    free(s->comps);
    dfm_free(s->roots, s->nroots);
    /* Embedded waves are owned by their components; file waves by the cache. */
    if (s->paint_tex)
        SDL_DestroyTexture(s->paint_tex);
    if (s->video)
        video_close(s->video);
    free(s->paint_bg);
    free(s->paint_px);
    free(s);
}

Comp *scene_find(Scene *s, const char *name)
{
    for (int i = 0; i < s->ncomps; i++)
        if (str_ieq(s->comps[i].name, name))
            return &s->comps[i];
    return NULL;
}

Comp *scene_find_prefix(Scene *s, const char *prefix)
{
    size_t n = strlen(prefix);
    for (int i = 0; i < s->ncomps; i++)
        if (strncasecmp(s->comps[i].name, prefix, n) == 0)
            return &s->comps[i];
    return NULL;
}

static int comp_frame_selector(Comp *c)
{
    if (c->is_anim && c->anim_playing) {
        if (c->anim_index >= 0 && c->anim_index < c->nklatki)
            return c->klatki[c->anim_index];
        return -2;
    }
    switch (c->state) {
    case ST_NORMAL: return c->normal;
    case ST_ABNORMAL: return c->abnormal;
    case ST_SPECIAL: return c->special;
    }
    return c->normal;
}

void comp_rect(Scene *s, Comp *c, SDL_FRect *out)
{
    float x = (float)(s->origin_x + c->left);
    float y = (float)(s->origin_y + c->top);
    float w = (float)c->width;
    float h = (float)c->height;
    if ((c->autosize || c->align_client) && c->tex) {
        w = (float)c->frame_w;
        h = (float)c->frame_h;
    }
    if (c->cls == CC_WYSUN)
        y += c->slide;
    out->x = x;
    out->y = y;
    out->w = w;
    out->h = h;
}

bool comp_contains(Scene *s, Comp *c, int x, int y)
{
    SDL_FRect r;
    comp_rect(s, c, &r);
    if (!c->visible)
        return false;
    if ((float)x < r.x || (float)y < r.y || (float)x >= r.x + r.w || (float)y >= r.y + r.h)
        return false;
    if (s->module == 13 && c->name[0] && fix_on(FIX_SZCZEGOLY) &&
        (c->name[0] == 'x' || c->name[0] == 'y') &&
        isdigit((unsigned char)c->name[1])) {
        /* Port fix FIX_SZCZEGOLY: the invisible difference hotspots are
           ellipse-shaped (the drawn markers are); off, the whole rectangle
           counts (unverified). */
        float cx = r.x + (r.w - 1) * 0.5f;
        float cy = r.y + (r.h - 1) * 0.5f;
        float rx = (r.w - 1) * 0.5f;
        float ry = (r.h - 1) * 0.5f;
        if (rx <= 0 || ry <= 0)
            return false;
        float dx = ((float)x - cx) / rx;
        float dy = ((float)y - cy) / ry;
        return dx * dx + dy * dy <= 1.0f;
    }
    if (c->mask && c->mask_shape && c->mask_mouse) {
        int sel = comp_frame_selector(c);
        int frame = sel <= 0 ? 0 : sel - 1;
        int mx = (int)((float)x - (s->origin_x + c->left));
        int my = (int)((float)y - (s->origin_y + c->top));
        if (c->tex && c->frame_w > 0)
            mx += frame * c->frame_w;
        if (mx >= 0 && my >= 0 && mx < c->mask_w && my < c->mask_h)
            return c->mask[my * c->mask_w + mx] != 0;
        return false;
    }
    return true;
}

static bool is_interactive(Comp *c)
{
    switch (c->cls) {
    case CC_ZAMIEN:
    case CC_WYSUN:
    case CC_HOTSPOT:
        return true;
    case CC_IMAGE:
        return c->modal_set || c->click_file[0] || c->click_file2[0];
    default:
        return false;
    }
}

int scene_hit_index(Scene *s, int x, int y)
{
    for (int i = s->ncomps - 1; i >= 0; i--) {
        Comp *c = &s->comps[i];
        if (!is_interactive(c))
            continue;
        if (comp_contains(s, c, x, y))
            return i;
    }
    return -1;
}

Comp *scene_hit(Scene *s, int x, int y)
{
    int i = scene_hit_index(s, x, y);
    return i >= 0 ? &s->comps[i] : NULL;
}

static void play_state_wave(Scene *s, Comp *c, CompState st)
{
    if (st == ST_ABNORMAL && c->autoplay_abnormal && c->wav_abnormal)
        audio_play(c->wav_abnormal, 1.0f);
    else if (st == ST_NORMAL && c->autoplay_normal && c->wav_normal)
        audio_play(c->wav_normal, 1.0f);
}

void comp_set_state(Scene *s, Comp *c, CompState st)
{
    if (c->state == st)
        return;
    c->state = st;
    if (c->cls == CC_ZAMIEN && (st == ST_NORMAL || st == ST_ABNORMAL)) {
        /* TZamienBMP.ToNormal/ToAbnormal (ABC.EXE 1010:04c2/051c) paint the
           control at once through Paint (1010:0486 -> 1018:18a6), not by
           invalidating it, so it lands over later siblings (the word
           screen's big train over the letters).  ToNormal with a -2 normal
           frame calls DrawBackground (+0x7c) instead. */
        c->direct_paint = ++s->direct_paints;
        c->direct_paint_bg = st == ST_NORMAL && c->normal == -2;
    }
    if (c->cls == CC_WYSUN) {
        /* TWysunBMP (ABC.EXE 1008:37f1/378f/387d): hovering only starts the
           crayon rising; it turns abnormal, and speaks, when it reaches the
           top (unless _WaveFirstAbnormal).  Leaving first cancels the cue. */
        c->hover_wave_pending = st == ST_ABNORMAL && c->autoplay_abnormal && c->wav_abnormal;
    } else {
        play_state_wave(s, c, st);
    }
}

void comp_play_click(Scene *s, Comp *c)
{
    MIX_Audio *a = NULL;
    bool word_voice = s->module == 3 &&
                      (str_ieq(c->name, "sylaby") || str_ieq(c->name, "rzecz")) &&
                      c->wav_click && c->wav_click2;
    if (word_voice) {
        /* THotSpot.Click (ABC.EXE 1018:1deb): with _WaveClickFile2 set, a
           flag flips before each click's sound and selects the file: the
           first click plays _WaveClickFile2, then they alternate. */
        c->click_alt_second = !c->click_alt_second;
        a = c->click_alt_second ? c->wav_click2 : c->wav_click;
        if (getenv("ABC_DEBUG"))
            fprintf(stderr, "word voice %s -> %s\n", c->name,
                    a == c->wav_click2 ? "second" : "first");
    } else if (c->state == ST_ABNORMAL) {
        /* Hover-only components (e.g. the HELP pencil) are already in the
           abnormal state when clicked.  They still use their normal click
           file, not the generic/default player. */
        if (c->wav_click2)
            a = c->wav_click2;
        else if (c->wav_click)
            a = c->wav_click;
        else if (c->wav_abnormal)
            a = c->wav_abnormal;
        else if (c->wav_normal)
            a = c->wav_normal;
    } else {
        if (c->wav_click)
            a = c->wav_click;
        else if (c->wav_abnormal)
            a = c->wav_abnormal;
        else if (c->wav_normal)
            a = c->wav_normal;
    }
    c->hover_wave_pending = false;
    if (getenv("ABC_DEBUG"))
        fprintf(stderr, "click %-12s state=%d audio=%s\n", c->name,
                (int)c->state, a ? "yes" : (s->wav_default ? "default" : "none"));
    /* A help cue may be several seconds long: restart it instead of layering
       another copy on top of the one already playing. */
    if (str_ieq(c->name, "kHelp"))
        audio_stop_all();
    if (a)
        audio_play(a, 1.0f);
    else if (s->wav_default)
        audio_play(s->wav_default, 1.0f);
}

void comp_anim_start(Scene *s, Comp *c, bool show)
{
    if (!c->is_anim)
        return;
    if (show)
        c->visible = true;
    c->anim_index = 0;
    c->anim_playing = true;
    c->anim_next = clock_ms() + (uint64_t)c->interval;
}

void scene_request(Scene *s, int id)
{
    if (!s->request_pending) {
        s->request_pending = true;
        s->request_id = id;
    }
}

void scene_complete(Scene *s, int delay_ms)
{
    if (s->complete)
        return;
    s->complete = true;
    s->complete_at = clock_ms();
    s->complete_delay_ms = delay_ms;
    /* Puzzle's _WaveLicznik is the long spoken congratulation; it belongs
       at the end, not on each placed piece. */
    bool zg = s->module >= 15 && s->module <= 18;
    if ((s->module == 11 || s->module == 13 || zg) && s->wav_count) {
        if (getenv("ABC_DEBUG"))
            log_info("zg/activity completion cue");
        audio_play(s->wav_count, 1.0f);
    } else if (s->wav_ok) {
        audio_play(s->wav_ok, 1.0f);
    } else if (s->wav_count) {
        audio_play(s->wav_count, 1.0f);
    }
}

void scene_toast(Scene *s, const char *msg, int ms)
{
    snprintf(s->toast, sizeof(s->toast), "%s", msg ? msg : "");
    s->toast_until = clock_ms() + (uint64_t)ms;
}

void scene_set_player(Scene *s, int x, int y)
{
    s->player_x = x;
    s->player_y = y;
    s->player_init = true;
}

void scene_set_no_hover(Scene *s, bool no_hover)
{
    s->no_hover = no_hover;
}

/* Nearest interactive component within `slop` logical pixels.  Exact hits win
   in z-order; otherwise the nearest centre is used.  This is what makes small
   swatches, media buttons and Szczegoly ellipses usable with a fingertip. */
int scene_hit_near(Scene *s, int x, int y, int slop)
{
    for (int i = s->ncomps - 1; i >= 0; i--) {
        Comp *c = &s->comps[i];
        if (!is_interactive(c) || !c->visible)
            continue;
        if (s->module == 13 && c->found && c->name[0] &&
            (c->name[0] == 'x' || c->name[0] == 'y') && isdigit((unsigned char)c->name[1]))
            continue;
        if (comp_contains(s, c, x, y))
            return i;
    }
    int best = -1;
    float best_dist = 1e9f;
    for (int i = s->ncomps - 1; i >= 0; i--) {
        Comp *c = &s->comps[i];
        if (!is_interactive(c) || !c->visible)
            continue;
        if (s->module == 13 && c->found && c->name[0] &&
            (c->name[0] == 'x' || c->name[0] == 'y') && isdigit((unsigned char)c->name[1]))
            continue;
        SDL_FRect r;
        comp_rect(s, c, &r);
        float dx = 0.0f, dy = 0.0f;
        if ((float)x < r.x) dx = r.x - (float)x;
        else if ((float)x > r.x + r.w) dx = (float)x - (r.x + r.w);
        if ((float)y < r.y) dy = r.y - (float)y;
        else if ((float)y > r.y + r.h) dy = (float)y - (r.y + r.h);
        float edge = sqrtf(dx * dx + dy * dy);
        if (edge > (float)slop)
            continue;
        float cx = r.x + r.w * 0.5f;
        float cy = r.y + r.h * 0.5f;
        float dist = hypotf((float)x - cx, (float)y - cy);
        if (edge == 0.0f)
            dist = 0.0f;
        if (dist < best_dist) {
            best_dist = dist;
            best = i;
        }
    }
    return best;
}

void scene_mouse_down(Scene *s, int x, int y)
{
    s->mouse_down = true;
    s->drag_idx = -1;
    s->drag_moved = false;
    modules_mouse_down(s, x, y);
}

void scene_mouse_up(Scene *s, int x, int y)
{
    modules_mouse_up(s, x, y);
    s->mouse_down = false;
    s->drag_idx = -1;
    s->drag_moved = false;
}

SDL_Surface *scene_bmp_surface(DfmValue *v)
{
    return bmp_surface(v);
}

uint32_t scene_sample_bmp(DfmComponent *src)
{
    if (!src)
        return 0;
    DfmValue *v = dfm_prop(src, "_BMP.Data");
    if (!v)
        v = dfm_prop(src, "Picture.Data");
    SDL_Surface *surf = bmp_surface(v);
    if (!surf)
        return 0;
    SDL_Surface *rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(surf);
    if (!rgba)
        return 0;
    int frames = (int)dfm_int(src, "_BMPIlosc", 1);
    if (frames < 1)
        frames = 1;
    int fw = rgba->w / frames;
    /* Palette swatches are flat colour chips with a black outline.  Sample
       the middle of the first frame; the old five-point/brightest-pixel
       heuristic picked highlights or the pale tray background and made many
       colours paint white. */
    int x = fw / 2;
    int y = rgba->h / 2;
    uint32_t best = ((uint32_t *)rgba->pixels)[y * (rgba->pitch / 4) + x];
    SDL_DestroySurface(rgba);
    return best | 0xFF000000u;
}

static void hover_update(Scene *s);

void scene_pointer_moved(Scene *s)
{
    hover_update(s);
    modules_pointer_moved(s);
}

static void hover_update(Scene *s)
{
    int hit = scene_hit_index(s, s->mouse_x, s->mouse_y);
    /* The previous hot spot gets MouseOut before the new one turns abnormal
       (ABC.EXE 1018:2432), which orders their direct paints. */
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (!c->hover_lock && i != hit && c->move_to_normal && c->state == ST_ABNORMAL)
            comp_set_state(s, c, ST_NORMAL);
    }
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (!c->hover_lock && i == hit && c->move_to_abnormal && c->state == ST_NORMAL)
            comp_set_state(s, c, ST_ABNORMAL);
    }
}

static void hover_wave_update(Scene *s)
{
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (!c->hover_wave_pending)
            continue;
        if (s->no_hover) {
            c->hover_wave_pending = false;   /* port addition: no hover cues */
            continue;
        }
        if (c->state != ST_ABNORMAL) {
            c->hover_wave_pending = false;
            continue;
        }
        if (c->cls == CC_WYSUN ? c->slide <= 0.0f : s->now >= c->hover_wave_at) {
            c->hover_wave_pending = false;
            if (c->wav_abnormal)
                audio_play(c->wav_abnormal, 1.0f);
        }
    }
}

static void anim_update(Scene *s)
{
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (!c->is_anim || !c->anim_playing)
            continue;
        if (s->now < c->anim_next)
            continue;
        c->anim_index++;
        if (c->anim_index >= c->nklatki || c->klatki[c->anim_index] == 0) {
            if (c->loop_anim) {
                c->anim_index = 0;
            } else {
                c->anim_playing = false;
                if (str_ieq(c->name, "AnimZle"))
                    c->visible = false;
            }
        }
        c->anim_next = s->now + (uint64_t)c->interval;
    }
}

/* TFTelewizorek.aviNotify (ABC.EXE 1000:0e89): when a clip ends, the
   three media buttons turn normal, Ekran hides and the music starts anew. */
static void release_media_buttons(Scene *s)
{
    if (s->module != 3)
        return;
    static const char *buttons[] = {"KlTabl", "KlKamera", "KlAparat"};
    bool changed = false;
    for (int i = 0; i < 3; i++) {
        Comp *c = scene_find(s, buttons[i]);
        if (c && c->state != ST_NORMAL) {
            c->state = ST_NORMAL;
            changed = true;
        }
    }
    if (changed && getenv("ABC_DEBUG"))
        log_info("TV media buttons released after playback");
}

static void restart_scene_music(Scene *s)
{
    if (!s->video_stop_music)
        return;
    s->video_stop_music = false;
    /* aviNotify calls TRandomMediaPlayer.PlayRandom: a new random track
       from its start, not the interrupted one. */
    audio_music_stop();
    if (s->nmusic <= 0)
        return;
    const char *paths[4];
    for (int i = 0; i < s->nmusic; i++)
        paths[i] = s->music_paths[i];
    audio_music_play(paths, s->nmusic, true, s->music_sig);
    if (getenv("ABC_DEBUG"))
        log_info("video ended: background music restored (new random track)");
}

void scene_update(Scene *s, float dt)
{
    s->now = clock_ms();
    /* Hover is not polled: the original changes it only on WM_MOUSEMOVE
       (THotSpot.MouseMove ABC.EXE 1018:1bc6, MouseIn 1018:1d31, MouseOut
       1018:1da1 sent by TImageHotSpot 1018:248b/1018:2432), so a scene that
       appears under a still pointer shows no hover until the mouse moves.
       scene_pointer_moved() runs it. */
    hover_wave_update(s);
    anim_update(s);

    if (s->has_toolbar) {
        /* Each crayon is an independent TWysunBMP: hover its visible tip (or
           the raised crayon) to slide it up; leaving slides only that crayon
           down, leaving its triangular tip visible. */
        for (int i = 0; i < s->ncomps; i++) {
            Comp *c = &s->comps[i];
            if (c->cls != CC_WYSUN)
                continue;
            bool over = comp_contains(s, c, s->mouse_x, s->mouse_y);
            if (s->no_hover)
                over = true; /* port addition: crayons stay raised without hover */
            /* _Skok pixels per timer tick (_TimerInterval at the Win16 tick). */
            float target = over ? 0.0f : (float)c->slide_max;
            int period = clock_win16_period(c->interval > 0 ? c->interval : 1);
            if (!c->anim_next)
                c->anim_next = s->now + (uint64_t)period;
            while (s->now >= c->anim_next) {
                c->anim_next += (uint64_t)period;
                if (c->slide > target) {
                    c->slide -= (float)c->slide_speed;
                    if (c->slide < target) c->slide = target;
                } else if (c->slide < target) {
                    c->slide += (float)c->slide_speed;
                    if (c->slide > target) c->slide = target;
                }
            }
        }
    }

    modules_update(s, dt);

    /* A finished activity stays on screen: no game form returns by itself
       (their handlers, ABC.EXE 1000:2da3-3797, 1008:0889-15c5, never set
       ModalResult, and no TSprawdzanie.OnLicznik is wired). */

    if (s->video && !video_tick(s->video, s->now)) {
        video_close(s->video);
        s->video = NULL;
        release_media_buttons(s);
        restart_scene_music(s);
    }
    if (s->video_until && s->now >= s->video_until) {
        s->video_until = 0;
        release_media_buttons(s);
    }
    if (s->toast_until && s->now >= s->toast_until)
        s->toast_until = 0;

    if (s->paint_dirty && s->paint_tex) {
        SDL_UpdateTexture(s->paint_tex, NULL, s->paint_px, ABC_W * (int)sizeof(uint32_t));
        s->paint_dirty = false;
    }
}

static bool comp_drawable(Comp *c)
{
    switch (c->cls) {
    case CC_IMAGE:
    case CC_ZAMIEN:
    case CC_WYSUN:
    case CC_ANIM:
    case CC_MAPOWANIE:
    case CC_PRZESUN:
    case CC_LABIRYNT:
        return true;
    default:
        return false;
    }
}

/* The scene's background picture (its TImageHotSpot) under a rectangle:
   what THotSpot draws for frame 0 and what shows where nothing is drawn.
   (With _BMPCanvas the original restores the screen it saved behind the
   component at its first paint; the background picture stands in.) */
static void draw_background_under(Scene *s, const SDL_FRect *r)
{
    for (int i = 0; i < s->ncomps; i++) {
        Comp *bg = &s->comps[i];
        if (bg->cls != CC_IMAGE || !bg->align_client || !bg->tex)
            continue;
        SDL_FRect src = {r->x - (float)s->origin_x, r->y - (float)s->origin_y, r->w, r->h};
        SDL_RenderTexture(s->renderer, bg->tex, &src, r);
        return;
    }
}

/* Rectangle/Ellipse(2,2,W-2,H-2) with a 4-px solid pen and a clear brush. */
static void draw_pen4_outline(Scene *s, const SDL_FRect *r, uint32_t color, bool ellipse)
{
    SDL_SetRenderDrawColor(s->renderer, (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF, 255);
    if (!ellipse) {
        /* Pen centred on the outline of (2,2)-(W-3,H-3): pixels 0..3 inside each edge. */
        SDL_FRect e[4] = {{r->x, r->y, r->w, 4}, {r->x, r->y + r->h - 4, r->w, 4},
                          {r->x, r->y, 4, r->h}, {r->x + r->w - 4, r->y, 4, r->h}};
        SDL_RenderFillRects(s->renderer, e, 4);
        return;
    }
    /* Ellipse(2,2,W-2,H-2) excludes the right/bottom edge, so its centre is
       at ((W-2)/2, (H-2)/2) in pixel coordinates; the 4-px pen straddles the
       outline.  GDI's wide-pen rasteriser is not reproduced exactly (Wine's
       differs from the port by ~10% of the ring's pixels; R8 masks it). */
    float cx = (r->w - 2) / 2, cy = (r->h - 2) / 2;
    float ax = (r->w - 1) / 2, ay = (r->h - 1) / 2, bx = ax - 4, by = ay - 4;
    for (int y = 0; y < (int)r->h; y++) {
        float dy = (float)y - cy;
        for (int x = 0; x < (int)r->w; x++) {
            float dx = (float)x - cx;
            bool in_outer = (dx * dx) / (ax * ax) + (dy * dy) / (ay * ay) < 1.0f;
            bool in_inner = bx > 0 && by > 0 && (dx * dx) / (bx * bx) + (dy * dy) / (by * by) <= 1.0f;
            if (in_outer && !in_inner)
                SDL_RenderPoint(s->renderer, r->x + (float)x, r->y + (float)y);
        }
    }
}

static void render_comp(Scene *s, Comp *c)
{
    if (!comp_drawable(c))
        return;
    if (getenv("ABC_DEBUG"))
        fprintf(stderr, "draw %-12s vis=%d tex=%p state=%d sel=%d\n", c->name,
                (int)c->visible, (void *)c->tex, (int)c->state, comp_frame_selector(c));
    if (!c->visible)
        return;
    if (c->baked_overlay)
        return;
    /* THotSpot.Paint (ABC.EXE 1018:138b) after SetFrame (1018:103c) picks
       the number: _BMPNumerSpecial when _Special, else the normal or
       abnormal one.  Then:
         -2  nothing
          0  the background under the component (virtual +0x7c, 1018:1804)
         -1  Canvas.Rectangle(0,0,W,H): default 1-px black pen, Color brush
         -3  Rectangle(2,2,W-2,H-2), 4-px pen in Color, clear brush
         -4  the same as an Ellipse
         n   bitmap frame n (source x = (n-1) * width / _BMPIlosc). */
    int n = comp_frame_selector(c);
    if (n == -2)
        return;
    if (n <= 0) {
        SDL_FRect r;
        comp_rect(s, c, &r);
        if (n == 0) {
            draw_background_under(s, &r);
        } else if (n == -1) {
            SDL_SetRenderDrawColor(s->renderer, 0, 0, 0, 255);
            SDL_RenderFillRect(s->renderer, &r);
            SDL_FRect fill = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};
            SDL_SetRenderDrawColor(s->renderer, (c->color >> 16) & 0xFF,
                                   (c->color >> 8) & 0xFF, c->color & 0xFF, 255);
            SDL_RenderFillRect(s->renderer, &fill);
        } else if (n == -3 || n == -4) {
            draw_pen4_outline(s, &r, c->has_color ? c->color : 0, n == -4);
        }
        return;
    }
    if (!c->tex)
        return;
    if (c->cls == CC_LABIRYNT) {
        /* TLabirynt draws its letter centred on POld (ABC.EXE 1008:0598). */
        SDL_FRect d = {(float)(s->player_x - c->frame_w / 2), (float)(s->player_y - c->frame_h / 2),
                       (float)c->frame_w, (float)c->frame_h};
        SDL_FRect sr = {0, 0, (float)c->frame_w, (float)c->frame_h};
        SDL_RenderTexture(s->renderer, c->tex, &sr, &d);
        return;
    }
    int frame = n;
    if (frame > c->frame_count)
        frame = c->frame_count;
    SDL_FRect dst;
    comp_rect(s, c, &dst);
    SDL_FRect src;
    src.x = (float)((frame - 1) * c->frame_w);
    src.y = 0;
    src.w = (float)c->frame_w;
    src.h = (float)c->frame_h;
    if (c->cls == CC_PRZESUN) {
        src.x = (float)s->scroll;
        src.w = (float)c->width;
        src.h = (float)c->height;
        dst.w = (float)c->width;
        dst.h = (float)c->height;
    }
    SDL_RenderTexture(s->renderer, c->tex, &src, &dst);
}

static bool render_skipped(Scene *s, Comp *c)
{
    if (s->module == 10 && c->cls == CC_IMAGE)
        return true; /* replaced by the paint canvas */
    if (s->module == 11 && c->has_color && c->cls == CC_ZAMIEN &&
        c->name[0] == 'p' && isdigit((unsigned char)c->name[1])) {
        /* Once the matching piece is placed, drop the red cell and its
           grid border so the picture shows through around the piece. */
        int idx = atoi(c->name + 1);
        char kn[8];
        snprintf(kn, sizeof(kn), "k%02d", idx);
        Comp *k = scene_find(s, kn);
        if (k && k->placed)
            return true;
    }
    return false;
}

static int cmp_direct_paint(const void *a, const void *b)
{
    unsigned x = (*(Comp *const *)a)->direct_paint, y = (*(Comp *const *)b)->direct_paint;
    return x < y ? -1 : x > y;
}

/* Components that painted themselves since the form was drawn go over the
   z-order picture in the order they painted (see comp_set_state). */
static void render_direct_paints(Scene *s, int drag_idx)
{
    Comp **list = xmalloc((size_t)(s->ncomps + 1) * sizeof(Comp *));
    int n = 0;
    for (int i = 0; i < s->ncomps; i++) {
        Comp *c = &s->comps[i];
        if (c->direct_paint && i != drag_idx && !render_skipped(s, c))
            list[n++] = c;
    }
    qsort(list, (size_t)n, sizeof(Comp *), cmp_direct_paint);
    for (int i = 0; i < n; i++) {
        Comp *c = list[i];
        if (c->direct_paint_bg && c->state == ST_NORMAL) {
            if (comp_drawable(c) && c->visible && !c->baked_overlay) {
                SDL_FRect r;
                comp_rect(s, c, &r);
                draw_background_under(s, &r);
            }
        } else {
            render_comp(s, c);
        }
    }
    free(list);
}

void scene_render(Scene *s)
{
    SDL_Renderer *r = s->renderer;
    if (s->module == 10 && s->paint_tex) {
        SDL_FRect dst = {0, 0, ABC_W, ABC_H};
        SDL_RenderTexture(r, s->paint_tex, NULL, &dst);
    }
    int drag_idx = -1;
    if (s->module == 11 && s->drag_idx >= 0 && s->drag_idx < s->ncomps)
        drag_idx = s->drag_idx;
    for (int i = 0; i < s->ncomps; i++) {
        if (i == drag_idx)
            continue; /* drawn above the assembled picture */
        Comp *c = &s->comps[i];
        if (!render_skipped(s, c))
            render_comp(s, c);
    }
    render_direct_paints(s, drag_idx);
    if (drag_idx >= 0)
        render_comp(s, &s->comps[drag_idx]);

    modules_render_overlay(s);

    if (s->video) {
        SDL_Rect vr;
        if (s->video_fullscreen)
            vr = (SDL_Rect){0, 0, ABC_W, ABC_H};
        else
            vr = s->video_rect;
        video_render(s->video, r, vr);
    } else if (s->video_until) {
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_FRect vrect = {(float)s->video_rect.x, (float)s->video_rect.y,
                           (float)s->video_rect.w, (float)s->video_rect.h};
        SDL_RenderFillRect(r, &vrect);
        SDL_SetRenderDrawColor(r, 30, 120, 60, 255);
        SDL_FRect inner = {s->video_rect.x + 3, s->video_rect.y + 3,
                           s->video_rect.w - 6, s->video_rect.h - 6};
        SDL_RenderRect(r, &inner);
        font_draw(r, s->video_rect.x + 10, s->video_rect.y + 12, s->video_label, 2, 140, 255, 175);
        font_draw(r, s->video_rect.x + 10, s->video_rect.y + 40, "WIDEO W PRZYGOTOWANIU", 1, 120, 220, 150);
    }

    if (s->info_overlay) {
        SDL_SetRenderDrawColor(r, 0, 0, 0, 235);
        SDL_FRect all = {0, 0, ABC_W, ABC_H};
        SDL_RenderFillRect(r, &all);
        font_draw(r, 190, 170, "MOJE PIERWSZE ABC", 3, 255, 210, 40);
        font_draw(r, 210, 230, "1996 OPTIMUS NEXUS", 2, 220, 220, 220);
        font_draw(r, 225, 270, "AUTORZY: WIT I LUK", 2, 220, 220, 220);
        font_draw(r, 190, 340, "KLIKNIJ ABY POWROCIC", 1, 150, 150, 150);
    }

    if (s->toast_until) {
        SDL_SetRenderDrawColor(r, 0, 0, 0, 210);
        SDL_FRect t = {40, 420, 560, 36};
        SDL_RenderFillRect(r, &t);
        font_draw(r, 54, 430, s->toast, 1, 255, 255, 160);
    }
}

bool scene_click(Scene *s, int x, int y)
{
    if (s->video) {
        video_close(s->video);
        s->video = NULL;
        s->video_until = 0;
        release_media_buttons(s);
        restart_scene_music(s);
        return true;
    }
    if (s->info_overlay) {
        s->info_overlay = false;
        return true;
    }
    if (s->video_until) {
        s->video_until = 0;
        release_media_buttons(s);
        return true;
    }
    return scene_click_hit(s, x, y, scene_hit(s, x, y));
}

bool scene_click_hit(Scene *s, int x, int y, Comp *hit)
{
    if (getenv("ABC_DEBUG"))
        fprintf(stderr, "scene click %d,%d -> %s\n", x, y, hit ? hit->name : "-");
    if (modules_click(s, x, y, hit))
        return true;
    if (!hit)
        return false;

    comp_play_click(s, hit);
    CompState old = hit->state;
    if (hit->state == ST_NORMAL && hit->click_to_abnormal)
        hit->state = ST_ABNORMAL;
    else if (hit->state == ST_ABNORMAL && hit->click_to_normal)
        hit->state = ST_NORMAL;
    if (hit->state != old)
        play_state_wave(s, hit, hit->state);
    if (hit->auto_click_exit && hit->modal_set) {
        /* Word arrows and letter-playground objects carry the target word's
           click WAV.  Keep it alive through the scene switch instead of
           stopping it in scene_free. */
        bool word_arrow = s->module == 3 &&
            (str_ieq(hit->name, "browWyrL") || str_ieq(hit->name, "browWyrP"));
        bool letter_object = s->module == 2 &&
            hit->modal_result >= 3001 && hit->modal_result <= 3135;
        /* Letter objects: the original lets the word's recording continue
           over the word screen (observed, abc-re 05-modules §5.3).  Word
           arrows: port fix FIX_ENTRY_AUDIO (unverified). */
        if ((word_arrow && fix_on(FIX_ENTRY_AUDIO)) || letter_object)
            s->keep_audio_on_leave = true;
        scene_request(s, hit->modal_result);
    }
    return true;
}
