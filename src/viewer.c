#include "viewer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bmp.h"
#include "dfm.h"
#include "font.h"
#include "util.h"
#include "video.h"

typedef struct {
    char comp[64], prop[48], cls[48];
    const DfmValue *blob;
    int frames, interval;
} Item;

typedef struct {
    const char *root;
    char **scenes;       /* FRM file names, sorted by scene number */
    int nscenes, scene;
    DfmComponent **recs;
    int nrecs;
    Item *items;
    int nitems, item;
    SDL_Texture *tex;    /* current bitmap, all frames */
    int w, h, bpp, ncolors;
    char error[200];
    int frame;
    bool playing;
    uint64_t next_frame;
} Viewer;

static int scene_number(const char *name)
{
    return atoi(name);
}

static int cmp_scene(const void *a, const void *b)
{
    int x = scene_number(*(char *const *)a), y = scene_number(*(char *const *)b);
    return (x > y) - (x < y);
}

static bool is_bitmap(const DfmValue *v)
{
    const unsigned char *b = v->bin;
    int n = v->bin_len;
    return (n >= 2 && b[0] == 'B' && b[1] == 'M') ||
           (n >= 12 && memcmp(b, "\x07TBitmap", 8) == 0) ||
           (n >= 6 && b[4] == 'B' && b[5] == 'M');
}

static void collect(Viewer *v, const DfmComponent *c)
{
    for (int i = 0; i < c->nprops; i++) {
        const DfmValue *val = &c->props[i].v;
        if (val->type != DFM_BIN || !is_bitmap(val))
            continue;
        v->items = xrealloc(v->items, (size_t)(v->nitems + 1) * sizeof(Item));
        Item *it = &v->items[v->nitems++];
        snprintf(it->comp, sizeof(it->comp), "%s", c->name);
        snprintf(it->prop, sizeof(it->prop), "%s", c->props[i].name);
        snprintf(it->cls, sizeof(it->cls), "%s", c->cls);
        it->blob = val;
        /* Only the main sprite strip has frames; masks are single images. */
        bool strip = strcmp(c->props[i].name, "_BMP.Data") == 0;
        it->frames = strip ? (int)dfm_int(c, "_BMPIlosc", 1) : 1;
        if (it->frames < 1)
            it->frames = 1;
        it->interval = (int)dfm_int(c, "Interval", 0);
    }
    for (int i = 0; i < c->nchildren; i++)
        collect(v, c->children[i]);
}

static void load_bitmap(Viewer *v, SDL_Renderer *r)
{
    if (v->tex)
        SDL_DestroyTexture(v->tex);
    v->tex = NULL;
    v->error[0] = 0;
    v->frame = 0;
    if (v->item < 0 || v->item >= v->nitems)
        return;
    const Item *it = &v->items[v->item];
    const uint8_t *p;
    size_t len;
    BmpImage img;
    if (!bmp_unwrap(it->blob->bin, (size_t)it->blob->bin_len, &p, &len, v->error, sizeof(v->error)) ||
        !bmp_decode(p, len, &img, v->error, sizeof(v->error)))
        return;
    SDL_Surface *s = SDL_CreateSurface(img.w, img.h, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        for (int y = 0; y < img.h; y++) {
            uint8_t *row = (uint8_t *)s->pixels + (size_t)y * s->pitch;
            for (int x = 0; x < img.w; x++) {
                const uint8_t *c = img.indexed ? img.palette[img.index[(size_t)y * img.w + x]]
                                               : img.rgb + ((size_t)y * img.w + x) * 3;
                row[x * 4] = c[0];
                row[x * 4 + 1] = c[1];
                row[x * 4 + 2] = c[2];
                row[x * 4 + 3] = 255;
            }
        }
        v->tex = SDL_CreateTextureFromSurface(r, s);
        if (v->tex)
            SDL_SetTextureScaleMode(v->tex, SDL_SCALEMODE_NEAREST);
        SDL_DestroySurface(s);
    }
    v->w = img.w;
    v->h = img.h;
    v->bpp = img.bpp;
    v->ncolors = img.ncolors;
    bmp_free(&img);
}

static void load_scene(Viewer *v, SDL_Renderer *r, int index)
{
    dfm_free(v->recs, v->nrecs);
    v->recs = NULL;
    v->nrecs = 0;
    free(v->items);
    v->items = NULL;
    v->nitems = 0;
    v->item = 0;
    v->scene = (index % v->nscenes + v->nscenes) % v->nscenes;
    char rel[64];
    snprintf(rel, sizeof(rel), "FRM/%s", v->scenes[v->scene]);
    char *path = resolve_asset(v->root, rel);
    size_t len = 0;
    unsigned char *buf = read_file(path, &len);
    free(path);
    if (buf) {
        char err[200];
        v->recs = dfm_parse_checked(buf, len, &v->nrecs, err, sizeof(err));
        if (!v->recs)
            snprintf(v->error, sizeof(v->error), "%s", err);
        free(buf);
    }
    /* The parsed tree owns the blobs; the file buffer is no longer needed. */
    for (int i = 0; i < v->nrecs; i++)
        collect(v, v->recs[i]);
    load_bitmap(v, r);
}

static void draw(Viewer *v, SDL_Window *win, SDL_Renderer *r, bool present)
{
    int ww = 0, wh = 0;
    SDL_GetRenderOutputSize(r, &ww, &wh);
    /* Checkerboard behind the picture, so black and white edges show. */
    SDL_SetRenderDrawColor(r, 60, 60, 60, 255);
    SDL_RenderClear(r);
    SDL_SetRenderDrawColor(r, 80, 80, 80, 255);
    for (int y = 0; y < wh; y += 16)
        for (int x = (y / 16) % 2 * 16; x < ww; x += 32) {
            SDL_FRect q = {(float)x, (float)y, 16, 16};
            SDL_RenderFillRect(r, &q);
        }
    int ui = wh >= 700 ? 2 : 1;
    float top = (float)(font_text_height(ui) * 2 + 12);
    if (v->tex && v->nitems) {
        const Item *it = &v->items[v->item];
        int fw = v->w / it->frames;
        if (fw < 1)
            fw = v->w;
        float avail_w = (float)ww - 16, avail_h = (float)wh - top - 8;
        float scale = avail_w / (float)fw;
        if (avail_h / (float)v->h < scale)
            scale = avail_h / (float)v->h;
        if (scale > 1.0f)
            scale = (float)(int)scale;   /* integer zoom for small pictures */
        SDL_FRect src = {(float)(v->frame * fw), 0, (float)fw, (float)v->h};
        SDL_FRect dst = {((float)ww - fw * scale) / 2, top + (avail_h - v->h * scale) / 2,
                         fw * scale, v->h * scale};
        SDL_RenderTexture(r, v->tex, &src, &dst);
    }
    char line1[256], line2[256];
    if (v->nitems) {
        const Item *it = &v->items[v->item];
        snprintf(line1, sizeof(line1), "%s  %s (%s)  %s", v->scenes[v->scene], it->comp, it->cls,
                 it->prop);
        snprintf(line2, sizeof(line2), "%dx%d  %d bpp  %d colours  frame %d/%d  bitmap %d/%d%s",
                 v->w, v->h, v->bpp, v->ncolors, v->frame + 1, it->frames, v->item + 1,
                 v->nitems, v->error[0] ? "  ERROR" : "");
    } else {
        snprintf(line1, sizeof(line1), "%s  (no bitmaps)", v->scenes[v->scene]);
        snprintf(line2, sizeof(line2), "%s", v->error);
    }
    if (v->error[0] && v->nitems)
        snprintf(line2 + strlen(line2), sizeof(line2) - strlen(line2), ": %s", v->error);
    font_draw(r, 6, 4, line1, ui, 255, 255, 255);
    font_draw(r, 6, (float)(6 + font_text_height(ui)), line2, ui, 200, 200, 200);
    if (present)
        SDL_RenderPresent(r);
    char title[300];
    snprintf(title, sizeof(title), "Viewer: %s", line1);
    SDL_SetWindowTitle(win, title);
}

static int play_clip(SDL_Window *win, SDL_Renderer *r, const char *root, const char *name)
{
    char *path = resolve_asset(root, name);
    VideoPlayer *vp = path_exists(path) ? video_open(r, path) : NULL;
    if (!vp) {
        log_error("viewer: cannot play %s", path);
        free(path);
        return 1;
    }
    SDL_SetWindowTitle(win, path);
    free(path);
    bool run = true;
    while (run) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev))
            if (ev.type == SDL_EVENT_QUIT ||
                (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE))
                run = false;
        if (!video_tick(vp, SDL_GetTicks()))
            run = false;
        int ww = 0, wh = 0;
        SDL_GetRenderOutputSize(r, &ww, &wh);
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        SDL_RenderClear(r);
        int vw = video_width(vp), vh = video_height(vp);
        int k = ww / vw < wh / vh ? ww / vw : wh / vh;
        if (k < 1)
            k = 1;
        video_render(vp, r, (SDL_Rect){(ww - vw * k) / 2, (wh - vh * k) / 2, vw * k, vh * k});
        SDL_RenderPresent(r);
        SDL_Delay(5);
    }
    video_close(vp);
    return 0;
}

int viewer_run(SDL_Window *win, SDL_Renderer *r, const char *root, const char *name, bool once)
{
    if (name && str_iends(name, ".avi"))
        return play_clip(win, r, root, name);

    Viewer v = {.root = root};
    char *frm = resolve_asset(root, "FRM");
    int n = 0;
    char **names = dir_list(frm, &n);
    free(frm);
    for (int i = 0; i < n; i++)
        if (str_iends(names[i], ".frm")) {
            v.scenes = xrealloc(v.scenes, (size_t)(v.nscenes + 1) * sizeof(char *));
            v.scenes[v.nscenes++] = xstrdup(names[i]);
        }
    dir_list_free(names, n);
    if (!v.nscenes) {
        log_error("viewer: no scenes in %s", root);
        return 1;
    }
    qsort(v.scenes, (size_t)v.nscenes, sizeof(char *), cmp_scene);

    int start = 0;
    const char *want_comp = NULL;
    if (name && *name) {
        int id = atoi(name);
        for (int i = 0; i < v.nscenes; i++)
            if (scene_number(v.scenes[i]) == id)
                start = i;
        want_comp = strchr(name, '/');
        if (want_comp)
            want_comp++;
    }
    load_scene(&v, r, start);
    if (want_comp)
        for (int i = 0; i < v.nitems; i++)
            if (str_ieq(v.items[i].comp, want_comp)) {
                v.item = i;
                load_bitmap(&v, r);
                break;
            }

    bool run = !once;
    if (once)
        draw(&v, win, r, false);
    int status = v.error[0] ? 1 : 0;
    while (run) {
        SDL_Event ev;
        if (SDL_WaitEventTimeout(&ev, 20)) {
            do {
                if (ev.type == SDL_EVENT_QUIT) {
                    run = false;
                } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                    int frames = v.nitems ? v.items[v.item].frames : 1;
                    switch (ev.key.key) {
                    case SDLK_ESCAPE: run = false; break;
                    case SDLK_RIGHT:
                        if (v.nitems) { v.item = (v.item + 1) % v.nitems; load_bitmap(&v, r); }
                        break;
                    case SDLK_LEFT:
                        if (v.nitems) { v.item = (v.item + v.nitems - 1) % v.nitems; load_bitmap(&v, r); }
                        break;
                    case SDLK_DOWN: case SDLK_PAGEDOWN: load_scene(&v, r, v.scene + 1); break;
                    case SDLK_UP: case SDLK_PAGEUP: load_scene(&v, r, v.scene - 1); break;
                    case SDLK_HOME: v.frame = 0; break;
                    case SDLK_END: v.frame = frames - 1; break;
                    case SDLK_PERIOD: v.frame = (v.frame + 1) % frames; break;
                    case SDLK_COMMA: v.frame = (v.frame + frames - 1) % frames; break;
                    case SDLK_SPACE: v.playing = !v.playing; v.next_frame = SDL_GetTicks(); break;
                    default: break;
                    }
                }
            } while (SDL_PollEvent(&ev));
        }
        if (v.playing && v.nitems && v.items[v.item].frames > 1 && SDL_GetTicks() >= v.next_frame) {
            v.frame = (v.frame + 1) % v.items[v.item].frames;
            int iv = v.items[v.item].interval > 0 ? v.items[v.item].interval : 150;
            v.next_frame = SDL_GetTicks() + (uint64_t)iv;
        }
        draw(&v, win, r, true);
    }
    if (v.tex)
        SDL_DestroyTexture(v.tex);
    dfm_free(v.recs, v.nrecs);
    free(v.items);
    for (int i = 0; i < v.nscenes; i++)
        free(v.scenes[i]);
    free(v.scenes);
    return status;
}
