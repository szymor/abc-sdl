#define _GNU_SOURCE
#include "audio.h"
#include "font.h"
#include "platform/platform.h"
#include "scene.h"
#include "clock.h"
#include "fixes.h"
#include "rng.h"
#include "settings.h"
#include "touch.h"
#include "viewer.h"
#include "util.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>


typedef struct {
    const char *data_root;
    const char *addon_root;
    int start_id;
    int scale;
    bool fullscreen;
    bool mute;
    int shot_id;
    const char *shot_out;
    const char *script;
    bool choose_data;
    bool view;
    const char *view_name;
    bool original;
} Options;

static bool dir_exists(const char *path)
{
    return path_is_dir(path);   /* folders, CD images and folders inside them */
}

/* A content root holds ABC.EXE and FRM/.  `candidate` may be a folder, a
   CD image (.iso/.mdf/.bin) or a folder inside one; for an image whose files
   sit one folder down, that folder is used.  Returns a malloc'ed root or
   NULL. */
static char *content_root(const char *candidate)
{
    if (!candidate || !*candidate)
        return NULL;
    char *exe = resolve_asset(candidate, "ABC.EXE");
    char *frm = resolve_asset(candidate, "FRM");
    bool ok = path_exists(exe) && path_is_dir(frm);
    free(exe);
    free(frm);
    if (ok)
        return xstrdup(candidate);
    if (!path_is_image(candidate) || strchr(candidate, '|'))
        return NULL;
    int n = 0;
    char **names = dir_list(candidate, &n);
    char *found = NULL;
    for (int i = 0; i < n && !found; i++) {
        char *sub = path_join(candidate, names[i]);
        if (path_is_dir(sub)) {
            char *e = resolve_asset(sub, "ABC.EXE");
            char *f = resolve_asset(sub, "FRM");
            if (path_exists(e) && path_is_dir(f))
                found = xstrdup(sub);
            free(e);
            free(f);
        }
        free(sub);
    }
    dir_list_free(names, n);
    return found;
}

#ifndef NDEBUG
/* Development builds only: the original's ABC.INI (Glowny=) and the usual
   checkout locations.  Release builds drop these (docs/PLAN.md). */
static char *ini_root(void)
{
    size_t len = 0;
    unsigned char *data = read_file("ABC.INI", &len);
    if (!data)
        data = read_file("abc.ini", &len);
    if (!data)
        return NULL;
    char *root = NULL;
    char *save = NULL;
    for (char *line = strtok_r((char *)data, "\r\n", &save); line;
         line = strtok_r(NULL, "\r\n", &save)) {
        while (*line == ' ' || *line == '\t')
            line++;
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *key = line;
        char *val = eq + 1;
        char *end = key + strlen(key);
        while (end > key && (end[-1] == ' ' || end[-1] == '\t'))
            *--end = 0;
        while (*val == ' ' || *val == '\t')
            val++;
        if (strcasecmp(key, "Glowny") == 0)
            root = xstrdup(val);
    }
    free(data);
    return root;
}
#endif

/* Data root without asking: --data, the platform's imported copy
   (Android), $ABC_DATA, the remembered choice, then (development builds)
   ABC.INI and checkout folders.  NULL if none holds the game. */
static char *pick_data_root(const char *requested)
{
    if (requested) {
        char *r = content_root(requested);
        if (!r)
            log_error("%s does not contain ABC.EXE and FRM/ (a folder or CD image of the disc)",
                      requested);
        return r;
    }
    const char *tries[4] = {platform_data_root_default(), getenv("ABC_DATA"),
                            settings_get("data"), NULL};
    for (int i = 0; i < 3; i++) {
        char *r = content_root(tries[i]);
        if (r)
            return r;
    }
#ifndef NDEBUG
    char *ini = ini_root();
    char *r = content_root(ini);
    free(ini);
    if (r)
        return r;
    static const char *candidates[] = {"abc", "docs/abc-re/abc", "../docs/abc-re/abc", NULL};
    for (int i = 0; candidates[i]; i++)
        if ((r = content_root(candidates[i])))
            return r;
#endif
    return NULL;
}

/* ---- first-run dialog (desktop) ----
   One system file picker, no SDL message box: SDL's X11 message box cannot
   draw UTF-8 (Polish letters came out garbled), while the file picker is
   the desktop's own (xdg portal, zenity, Windows common dialog).  The user
   picks a disc image, or ABC.EXE inside a folder with the game's files.
   SDL's dialogs are asynchronous and may answer on another thread: pump
   events until the callback has run. */
typedef struct {
    SDL_AtomicInt done;
    char *picked;
} DialogResult;

static void SDLCALL dialog_done(void *userdata, const char *const *files, int filter)
{
    (void)filter;
    DialogResult *r = userdata;
    if (files && files[0])
        r->picked = xstrdup(files[0]);
    else if (!files)
        log_warn("file dialog: %s", SDL_GetError());
    SDL_SetAtomicInt(&r->done, 1);
}

static char *ask_data_root(SDL_Window *window)
{
    static const SDL_DialogFileFilter filters[] = {
        {"Obraz płyty (ISO, MDF, BIN) lub ABC.EXE / Disc image or ABC.EXE", "iso;mdf;bin;img;exe"},
        {"Wszystkie pliki / All files", "*"},
    };
    const char *title =
        "Wskaż obraz płyty „Moje Pierwsze ABC” albo ABC.EXE w folderze z grą / "
        "Choose the disc image, or ABC.EXE in the game folder";
    for (;;) {
        DialogResult res = {{0}, NULL};
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, window);
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, (void *)filters);
        SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 2);
        SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title);
        SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, dialog_done, &res, props);
        SDL_DestroyProperties(props);
        while (!SDL_GetAtomicInt(&res.done)) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev))
                if (ev.type == SDL_EVENT_QUIT) {
                    /* The callback may still come; leak its string rather
                       than race with it. */
                    return NULL;
                }
            SDL_Delay(10);
        }
        if (!res.picked)
            return NULL;   /* cancelled */
        /* ABC.EXE stands for the folder that holds it. */
        if (str_iends(res.picked, ".exe")) {
            char *slash = strrchr(res.picked, '/');
#ifdef _WIN32
            char *bslash = strrchr(res.picked, '\\');
            if (!slash || (bslash && bslash > slash))
                slash = bslash;
#endif
            if (slash)
                *slash = 0;
        }
        char *root = content_root(res.picked);
        free(res.picked);
        if (root) {
            settings_set("data", root);
            log_info("data root remembered in %s", settings_path() ? settings_path() : "?");
            return root;
        }
        title = "To nie jest płyta „Moje Pierwsze ABC” — wybierz jeszcze raz / "
                "That is not the Moje Pierwsze ABC disc — choose again";
    }
}

static const char *pick_addon_root(const char *requested)
{
    static char buf[2048];
    if (requested && *requested) {
        snprintf(buf, sizeof(buf), "%s", requested);
        return buf;
    }
    const char *platform_root = platform_addon_root_default();
    if (platform_root && *platform_root && dir_exists(platform_root))
        return platform_root;
    if (dir_exists("addon"))
        return "addon";
    const char *base = SDL_GetBasePath();
    if (base) {
        char candidate[1200];
        snprintf(candidate, sizeof(candidate), "%s../addon", base);
        if (dir_exists(candidate)) {
            snprintf(buf, sizeof(buf), "%s", candidate);
            return buf;
        }
        snprintf(candidate, sizeof(candidate), "%saddon", base);
        if (dir_exists(candidate)) {
            snprintf(buf, sizeof(buf), "%s", candidate);
            return buf;
        }
    }
    return "addon";
}

/* Port addition (R9): the notices file shipped next to the program
   (tools/make_notices.py). */
static void print_notices(void)
{
    const char *base = SDL_GetBasePath();
    char path[1024];
    snprintf(path, sizeof(path), "%sTHIRD-PARTY-NOTICES.txt", base ? base : "");
    size_t len = 0;
    unsigned char *text = read_file(path, &len);
    if (text) {
        fwrite(text, 1, len, stdout);
        free(text);
        return;
    }
    puts("\"Moje Pierwsze ABC\" \xc2\xa9 1996 OPTIMUS NEXUS / \xe2\x80\x9eWiT & Luk\xe2\x80\x9d. "
         "Its content belongs to its owners;\n"
         "abc-sdl contains none of it and reads your own CD at run time.\n"
         "abc-sdl is MIT-licensed. This build has no THIRD-PARTY-NOTICES.txt next to\n"
         "the program (packages include one); see LICENSE and third_party/ in the source.");
}

static void usage(void)
{
    puts("Moje Pierwsze ABC - SDL3 re-implementation\n"
         "usage: abc-sdl [options]\n"
         "\n"
         "Playing:\n"
         "  --data PATH       the disc: a CD image (.iso, .mdf, .bin) or a folder with\n"
         "                    its files (ABC.EXE, FRM/ ...); without it the remembered\n"
         "                    choice ($ABC_DATA overrides), or a file picker on first run\n"
         "  --choose-data     open the file picker again and remember the new choice\n"
         "  --fullscreen      start fullscreen (F11 or Alt+Enter toggles)\n"
         "                    F10 cycles scaling: fit, integer, smooth (remembered)\n"
         "  --scale N         initial window size, N x 640x480 (default 2)\n"
         "  --mute            no sound\n"
         "  --original        turn every port fix off (closest to the 1996 original);\n"
         "                    single fixes: fix.NAME=0|1 in settings.ini\n"
         "  --list-fixes      list the port fixes, their state and evidence, and exit\n"
         "  --licenses        print the licences and the game-content note, and exit\n"
         "\n"
         "Development:\n"
         "  --start ID        scene to open (default 100 = splash; 1001 = train)\n"
         "  --addon DIR       project-made extra assets (default: ./addon or ../addon)\n"
         "  --view [NAME]     viewer: bitmaps of a scene (\"3046\", \"3046/rzecz\") or a\n"
         "                    clip (\"AVI/9_2.AVI\")\n"
         "  --shot ID         render scene ID as the game draws it to a PNG and exit\n"
         "  --out FILE        output PNG for --shot, or for --view (one view, then exit)\n"
         "  --script FILE     run a script, one command per line: scene ID, render,\n"
         "                    move X Y, click X Y, down X Y, up X Y, wait MS,\n"
         "                    shot FILE, dump, player X Y, seed N, fix NAME on|off,\n"
         "                    tap X Y, tdown X Y, tmove X Y, tup (touch input);\n"
         "                    stall MS (one slow frame: the clock jumps MS);\n"
         "                    time is virtual\n"
         "                    (wait advances it without sleeping), seed fixed at 1\n"
         "  --help            this text\n"
         "\n"
         "Format checks and dumps (scenes, bitmaps, MIDI) are in abc-tool.\n"
         "ABC_DEBUG=1 logs the engine's decisions.");
}

/* Whole-string integer in [lo, hi]; false (with a message) otherwise. */
static bool parse_int(const char *opt, const char *text, int lo, int hi, int *out)
{
    char *end = NULL;
    long v = strtol(text, &end, 10);
    if (!*text || *end || v < lo || v > hi) {
        log_error("%s: expected a number from %d to %d, got \"%s\"", opt, lo, hi, text);
        return false;
    }
    *out = (int)v;
    return true;
}

static bool parse_args(int argc, char **argv, Options *o)
{
    memset(o, 0, sizeof(*o));
    o->start_id = 100;
    o->scale = 2;
    o->shot_id = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool has_value = i + 1 < argc;
        if (strcmp(a, "--data") == 0 && has_value) {
            o->data_root = argv[++i];
        } else if (strcmp(a, "--addon") == 0 && has_value) {
            o->addon_root = argv[++i];
        } else if (strcmp(a, "--start") == 0 && has_value) {
            if (!parse_int(a, argv[++i], 1, 99999, &o->start_id))
                return false;
        } else if (strcmp(a, "--scale") == 0 && has_value) {
            if (!parse_int(a, argv[++i], 1, 8, &o->scale))
                return false;
        } else if (strcmp(a, "--fullscreen") == 0) {
            o->fullscreen = true;
        } else if (strcmp(a, "--mute") == 0) {
            o->mute = true;
        } else if (strcmp(a, "--shot") == 0 && has_value) {
            if (!parse_int(a, argv[++i], 1, 99999, &o->shot_id))
                return false;
        } else if (strcmp(a, "--out") == 0 && has_value) {
            o->shot_out = argv[++i];
        } else if (strcmp(a, "--script") == 0 && has_value) {
            o->script = argv[++i];
        } else if (strcmp(a, "--view") == 0) {
            o->view = true;
            if (has_value && argv[i + 1][0] != '-')
                o->view_name = argv[++i];
        } else if (strcmp(a, "--original") == 0) {
            o->original = true;
        } else if (strcmp(a, "--list-fixes") == 0) {
            fixes_load_settings();
            for (int k = i + 1; k < argc; k++)
                if (strcmp(argv[k], "--original") == 0)
                    fixes_original_profile();
            fixes_list();
            exit(0);
        } else if (strcmp(a, "--licenses") == 0) {
            print_notices();
            exit(0);
        } else if (strcmp(a, "--choose-data") == 0) {
            o->choose_data = true;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage();
            exit(0);
        } else {
            log_error(has_value || a[0] != '-' ? "unknown argument: %s"
                                                : "unknown argument or missing value: %s", a);
            usage();
            return false;
        }
    }
    if (o->shot_out && o->shot_id < 0 && !o->view) {
        log_error("--out needs --shot or --view");
        return false;
    }
    return true;
}

/* Port addition: how the 640x480 picture is scaled to the window
   (PORTING_GUIDELINES §3 Display: offer integer and smooth scaling).
   fit      largest size that fits, sharp pixels (the default)
   integer  whole-number zoom only, even pixels, borders around
   smooth   largest size that fits, filtered
   Remembered as scaling= in settings.ini; F10 cycles. */
typedef enum { SCALING_FIT, SCALING_INTEGER, SCALING_SMOOTH, SCALING_COUNT } Scaling;
static const char *const kScalingName[SCALING_COUNT] = {"fit", "integer", "smooth"};
static const char *const kScalingToast[SCALING_COUNT] = {
    "SKALOWANIE: DOPASOWANE", "SKALOWANIE: CALKOWITE", "SKALOWANIE: GLADKIE"};
static Scaling g_scaling = SCALING_FIT;

static void apply_canvas_scaling(SDL_Texture *canvas)
{
    if (canvas)
        SDL_SetTextureScaleMode(canvas, g_scaling == SCALING_SMOOTH ? SDL_SCALEMODE_LINEAR
                                                                    : SDL_SCALEMODE_NEAREST);
}

static void load_scaling_setting(void)
{
    const char *v = settings_get("scaling");
    for (int i = 0; v && i < SCALING_COUNT; i++)
        if (strcmp(v, kScalingName[i]) == 0)
            g_scaling = (Scaling)i;
}

static SDL_Rect fit_rect(SDL_Window *window)
{
    int ww = ABC_W, wh = ABC_H;
    SDL_GetWindowSizeInPixels(window, &ww, &wh);
    SDL_Rect safe = {0, 0, ww, wh};
    if (!SDL_GetWindowSafeArea(window, &safe) || safe.w <= 0 || safe.h <= 0) {
        safe = (SDL_Rect){0, 0, ww, wh};
    }
    float scale = fminf((float)safe.w / ABC_W, (float)safe.h / ABC_H);
    if (g_scaling == SCALING_INTEGER && scale >= 1.0f)
        scale = floorf(scale);   /* smaller than 640x480: fall back to fit */
    int w = (int)(ABC_W * scale);
    int h = (int)(ABC_H * scale);
    SDL_Rect r = {safe.x + (safe.w - w) / 2, safe.y + (safe.h - h) / 2, w, h};
    return r;
}

static void map_mouse(const SDL_Rect *dst, float wx, float wy, int *lx, int *ly)
{
    if (dst->w <= 0 || dst->h <= 0) {
        *lx = *ly = -1;
        return;
    }
    *lx = (int)((wx - dst->x) * ABC_W / dst->w);
    *ly = (int)((wy - dst->y) * ABC_H / dst->h);
}

static bool map_touch(SDL_Window *window, const SDL_Rect *dst, float nx, float ny,
                      int *lx, int *ly)
{
    int ww = 0, wh = 0;
    SDL_GetWindowSizeInPixels(window, &ww, &wh);
    float wx = nx * (float)ww;
    float wy = ny * (float)wh;
    map_mouse(dst, wx, wy, lx, ly);
    return *lx >= 0 && *ly >= 0 && *lx < ABC_W && *ly < ABC_H;
}

static bool save_png(SDL_Renderer *r, const char *path)
{
    SDL_Surface *surf = SDL_RenderReadPixels(r, NULL);
    if (!surf)
        return false;
    SDL_Surface *conv = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(surf);
    if (!conv)
        return false;
    bool ok = SDL_SavePNG(conv, path);
    SDL_DestroySurface(conv);
    return ok;
}

static char *screenshot_path(int id, const char *tag)
{
    const char *dir = platform_writable_dir();
    mkdir_p(dir);
    static char path[768];
    snprintf(path, sizeof(path), "%s/%s-%d-%llu.png", dir, tag, id,
             (unsigned long long)SDL_GetTicks());
    return path;
}

static int script_navigate(SDL_Renderer *r, const char *root, const char *addon,
                           Scene **ps, int *id)
{
    Scene *s = *ps;
    if (!s->request_pending)
        return 0;
    int next = s->request_id;
    s->request_pending = false;
    if (next == 9999)
        return -1;
    if (next <= 0)
        return 0;
    int mx = s->mouse_x, my = s->mouse_y;
    scene_free(s);
    *id = next;
    s = scene_load(r, root, addon, next);
    if (!s)
        return -1;
    s->mouse_x = mx;
    s->mouse_y = my;
    *ps = s;
    return 1;
}

static int run_script(SDL_Renderer *r, SDL_Texture *canvas, const char *root,
                      const char *addon, int start, const char *file)
{
    FILE *f = fopen(file, "r");
    if (!f) {
        log_error("cannot open script %s", file);
        return 1;
    }
    /* Scripts run on the virtual clock with a fixed seed: `wait` moves
       time forward without sleeping, so a run repeats exactly and takes as
       long as the work, not the waits. */
    clock_use_virtual(10000);
    rng_seed(1);
    TouchInput touch;   /* tap/tdown/tmove/tup drive the touch mapping */
    touch_reset(&touch);
    int id = start;
    Scene *s = scene_load(r, root, addon, id);
    if (!s) {
        fclose(f);
        return 1;
    }
    s->mouse_x = s->mouse_y = -1;
    char line[512];
    int rc = 0;
    int lineno = 0;
#define SCRIPT_ERROR(...)                                           \
    do {                                                            \
        log_error("%s:%d: ", file, lineno);                         \
        log_error(__VA_ARGS__);                                     \
        rc = 1;                                                     \
        goto done;                                                  \
    } while (0)
    while (fgets(line, sizeof(line), f)) {
        lineno++;
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || !*p)
            continue;
        char op[32] = {0};
        int x = 0, y = 0, ms = 0;
        char arg[400] = {0};
        int n = sscanf(p, "%31s", op);
        if (n != 1)
            continue;
        if (strcmp(op, "move") == 0 || strcmp(op, "click") == 0 ||
            strcmp(op, "down") == 0 || strcmp(op, "up") == 0) {
            if (sscanf(p, "%*s %d %d", &x, &y) != 2)
                SCRIPT_ERROR("%s needs X Y", op);
            s->mouse_x = x;
            s->mouse_y = y;
            /* A real mouse is over the target before it clicks: let the
               engine see the pointer there first. */
            scene_pointer_moved(s);
            if (strcmp(op, "click") == 0) {
                scene_mouse_down(s, x, y);
                scene_click(s, x, y);
                scene_mouse_up(s, x, y);
            } else if (strcmp(op, "down") == 0) {
                scene_mouse_down(s, x, y);
                scene_click(s, x, y);
            } else if (strcmp(op, "up") == 0) {
                scene_mouse_up(s, x, y);
            }
        } else if (strcmp(op, "tap") == 0 || strcmp(op, "tdown") == 0 ||
                   strcmp(op, "tmove") == 0) {
            if (sscanf(p, "%*s %d %d", &x, &y) != 2)
                SCRIPT_ERROR("%s needs X Y", op);
            if (strcmp(op, "tmove") == 0) {
                touch_move(&touch, s, x, y, (float)x, (float)y);
            } else {
                touch_down(&touch, s, 1, x, y, (float)x, (float)y);
                if (strcmp(op, "tap") == 0)
                    touch_up(&touch, s);
            }
        } else if (strcmp(op, "tup") == 0) {
            touch_up(&touch, s);
        } else if (strcmp(op, "wait") == 0) {
            if (sscanf(p, "%*s %d", &ms) != 1 || ms < 0)
                SCRIPT_ERROR("wait needs milliseconds");
            int steps = ms / 16;
            for (int i = 0; i < steps; i++) {
                clock_advance(16);
                touch_update(&touch, s);
                scene_update(s, 0.016f);
                audio_tick();
                int nr = script_navigate(r, root, addon, &s, &id);
                if (nr < 0) {
                    rc = 0;
                    goto done;
                }
            }
        } else if (strcmp(op, "stall") == 0) {
            /* One slow frame: the clock moves N ms in a single step. */
            if (sscanf(p, "%*s %d", &ms) != 1 || ms < 0)
                SCRIPT_ERROR("stall needs milliseconds");
            clock_advance((uint64_t)ms);
            touch_update(&touch, s);
            scene_update(s, 0.1f);
            audio_tick();
            if (script_navigate(r, root, addon, &s, &id) < 0) {
                rc = 0;
                goto done;
            }
        } else if (strcmp(op, "fix") == 0) {
            char fname[64] = {0}, fstate[8] = {0};
            if (sscanf(p, "%*s %63s %7s", fname, fstate) != 2 ||
                (strcmp(fstate, "on") != 0 && strcmp(fstate, "off") != 0))
                SCRIPT_ERROR("fix needs NAME on|off");
            FixId fid = fix_by_name(fname);
            if (fid == FIX_COUNT)
                SCRIPT_ERROR("unknown port fix \"%s\" (see --list-fixes)", fname);
            fix_set(fid, strcmp(fstate, "on") == 0);   /* applies to scenes loaded later */
        } else if (strcmp(op, "seed") == 0) {
            unsigned seed = 0;
            if (sscanf(p, "%*s %u", &seed) != 1)
                SCRIPT_ERROR("seed needs a number");
            rng_seed(seed);
        } else if (strcmp(op, "shot") == 0) {
            if (sscanf(p, "%*s %399s", arg) != 1)
                SCRIPT_ERROR("shot needs a file name");
            SDL_SetRenderTarget(r, canvas);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            scene_render(s);
            bool ok = save_png(r, arg);
            SDL_SetRenderTarget(r, NULL);
            log_info("script shot %s: %s", arg, ok ? "ok" : SDL_GetError());
        } else if (strcmp(op, "render") == 0) {
            SDL_SetRenderTarget(r, canvas);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            scene_render(s);
            SDL_SetRenderTarget(r, NULL);
        } else if (strcmp(op, "player") == 0) {
            if (sscanf(p, "%*s %d %d", &x, &y) != 2)
                SCRIPT_ERROR("player needs X Y");
            scene_set_player(s, x, y);
        } else if (strcmp(op, "dump") == 0) {
            printf("scene=%d found=%d target=%d sel=%d complete=%d player=%d,%d video=%d request=%d scroll=%d clip=%.0f\n",
                   s->id, s->found_count, s->target_count, s->selected_idx,
                   (int)s->complete, s->player_x, s->player_y, s->video ? 1 : 0,
                   s->request_pending ? s->request_id : 0, s->scroll,
                   video_clip_time(s->video));
        } else if (strcmp(op, "scene") == 0) {
            if (sscanf(p, "%*s %d", &x) != 1)
                SCRIPT_ERROR("scene needs an id");
            scene_free(s);
            id = x;
            s = scene_load(r, root, addon, id);
            if (!s) {
                rc = 1;
                goto done;
            }
            s->mouse_x = s->mouse_y = -1;
        } else {
            SCRIPT_ERROR("unknown command \"%s\"", op);
        }
        scene_update(s, 0.016f);
        if (s->print_requested) {
            SDL_SetRenderTarget(r, canvas);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
            SDL_RenderClear(r);
            scene_render(s);
            char out[160];
            snprintf(out, sizeof(out), "screenshots/script-print-%d-%llu.png",
                     s->id, (unsigned long long)SDL_GetTicks());
            mkdir_p("screenshots");
            bool ok = save_png(r, out);
            SDL_SetRenderTarget(r, NULL);
            log_info("script print %s: %s", out, ok ? "ok" : SDL_GetError());
            s->print_requested = false;
        }
        int nr = script_navigate(r, root, addon, &s, &id);
        if (nr < 0)
            goto done;
    }
done:
#undef SCRIPT_ERROR
    fclose(f);
    if (s)
        scene_free(s);
    return rc;
}

static bool g_touch_input = false;
static bool g_paused = false;
static bool g_background = false;
static bool g_sound_on = true;
static uint64_t g_last_back_ms = 0;

static void apply_input_mode(Scene *scene)
{
    if (scene)
        scene_set_no_hover(scene, g_touch_input);
}

static void toggle_fullscreen(SDL_Window *window)
{
    bool fs = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
    SDL_SetWindowFullscreen(window, !fs);
}

static void app_back(Scene **ps, int *scene_id, int *hist_n, int *history,
                     bool *running)
{
    Scene *s = *ps;
    if (g_paused) {
        g_paused = false;
        if (s && s->video)
            video_set_paused(s->video, false, clock_ms());
        if (g_sound_on)
            audio_music_resume();
        return;
    }
    if (!s) {
        *running = false;
        return;
    }
    if (s->info_overlay) {
        s->info_overlay = false;
        return;
    }
    if (s->video) {
        video_close(s->video);
        s->video = NULL;
        s->video_stop_music = false;
        if (g_sound_on)
            audio_music_resume();
        return;
    }
    if (*hist_n > 0) {
        int prev = history[--(*hist_n)];
        scene_free(s);
        *ps = NULL;
        *scene_id = prev;
        return;
    }
    uint64_t now = SDL_GetTicks();
    if (g_last_back_ms && now - g_last_back_ms < 2000) {
        *running = false;
    } else {
        g_last_back_ms = now;
        scene_toast(s, "NACISNIJ PONOWNIE ABY WYJSC", 1800);
    }
}

static void enter_pause(Scene *scene)
{
    if (g_paused)
        return;
    log_info("pause entered");
    g_paused = true;
    if (scene && scene->module == 1)
        modules_save_train_scroll(scene);
    audio_music_pause();
    audio_stop_all();
    /* A clip freezes with its soundtrack and continues on return (R4). */
    if (scene && scene->video)
        video_set_paused(scene->video, true, clock_ms());
}

static void leave_pause(Scene *scene)
{
    if (!g_paused)
        return;
    log_info("pause left");
    g_paused = false;
    if (scene && scene->video)
        video_set_paused(scene->video, false, clock_ms());
    if (g_sound_on)
        audio_music_resume();
}

#ifdef __ANDROID__
int SDL_main(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    Options opt;
    if (!parse_args(argc, argv, &opt))
        return 1;
    /* Port fixes: on by default, single ones from settings.ini, all off with
       --original (src/fixes.c). */
    fixes_load_settings();
    if (opt.original)
        fixes_original_profile();

    /* --data must name the game; otherwise the remembered or default root,
       or (interactive desktop runs) the first-run dialog below. */
    char *data_root = pick_data_root(opt.data_root);
    if (opt.data_root && !data_root)
        return 1;
    if (platform_is_android()) {
        /* Touch arrives through SDL_EVENT_FINGER_*; disable synthetic mouse
           events so a tap is not handled twice. */
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        log_error("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    SDL_DisableScreenSaver();

    int ww = ABC_W * opt.scale, wh = ABC_H * opt.scale;
    SDL_WindowFlags wflags = SDL_WINDOW_RESIZABLE;
    if (opt.shot_id >= 0 || opt.script || (opt.view && opt.shot_out))
        wflags |= SDL_WINDOW_HIDDEN;
    if (opt.fullscreen)
        wflags |= SDL_WINDOW_FULLSCREEN;
    if (platform_is_android()) {
        wflags = SDL_WINDOW_FULLSCREEN;
        ww = ABC_W;
        wh = ABC_H;
    }
    SDL_Window *window = SDL_CreateWindow("Moje Pierwsze ABC", ww, wh, wflags);
    if (!window) {
        log_error("cannot create window: %s", SDL_GetError());
        return 1;
    }
    if (!platform_is_android()) {
        SDL_SetWindowMinimumSize(window, 320, 240);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    SDL_Renderer *renderer = SDL_CreateRenderer(window, NULL);
    if (!renderer) {
        log_error("cannot create renderer: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    SDL_Texture *canvas = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                            SDL_TEXTUREACCESS_TARGET, ABC_W, ABC_H);
    if (!canvas) {
        log_error("cannot create canvas: %s", SDL_GetError());
        return 1;
    }
    load_scaling_setting();
    apply_canvas_scaling(canvas);

    if (!data_root && platform_is_android() && platform_data_root_default())
        data_root = xstrdup(platform_data_root_default());   /* imported by the Java side */
    if (!data_root && !opt.script && opt.shot_id < 0 && !opt.choose_data &&
        !(opt.view && opt.shot_out))
        data_root = ask_data_root(window);
    if (opt.choose_data) {
        free(data_root);
        data_root = ask_data_root(window);
    }
    if (!data_root) {
        log_error("no game data: pass --data FOLDER_OR_IMAGE or choose the disc when asked");
        SDL_DestroyTexture(canvas);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    opt.data_root = data_root;

    if (!opt.mute)
        audio_init();

    opt.addon_root = pick_addon_root(opt.addon_root);
    log_info("data root: %s", opt.data_root);
    log_info("addon root: %s%s", opt.addon_root,
             dir_exists(opt.addon_root) ? "" : " (missing)");

    if (opt.view) {
        int rc;
        if (opt.shot_out) {
            SDL_SetRenderTarget(renderer, canvas);
            rc = viewer_run(window, renderer, opt.data_root, opt.view_name, true);
            if (!save_png(renderer, opt.shot_out))
                rc = 1;
            log_info("wrote %s", opt.shot_out);
        } else {
            rc = viewer_run(window, renderer, opt.data_root, opt.view_name, false);
        }
        SDL_DestroyTexture(canvas);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        audio_shutdown();
        SDL_Quit();
        return rc;
    }

    if (opt.script) {
        int rc = run_script(renderer, canvas, opt.data_root, opt.addon_root,
                            opt.start_id, opt.script);
        SDL_DestroyTexture(canvas);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        audio_shutdown();
        SDL_Quit();
        return rc;
    }

    if (opt.shot_id >= 0) {
        Scene *s = scene_load(renderer, opt.data_root, opt.addon_root, opt.shot_id);
        if (!s) {
            SDL_DestroyTexture(canvas);
            SDL_DestroyRenderer(renderer);
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 1;
        }
        s->mouse_x = s->mouse_y = -1;
        scene_update(s, 0.016f);
        SDL_SetRenderTarget(renderer, canvas);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        scene_render(s);
        char *out = (char *)opt.shot_out;
        if (!out)
            out = screenshot_path(opt.shot_id, "scene");
        bool ok = save_png(renderer, out);
        log_info("wrote %s: %s", out, ok ? "ok" : SDL_GetError());
        scene_free(s);
        SDL_DestroyTexture(canvas);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        audio_shutdown();
        SDL_Quit();
        return ok ? 0 : 1;
    }

    int history[64];
    int hist_n = 0;
    bool running = true;
    int scene_id = opt.start_id;
    Scene *scene = NULL;
    TouchInput touch;
    touch_reset(&touch);
    g_touch_input = platform_is_android();
    g_sound_on = !opt.mute;
    uint64_t last = SDL_GetTicksNS();

    while (running) {
        if (!scene) {
            scene = scene_load(renderer, opt.data_root, opt.addon_root, scene_id);
            if (!scene) {
                log_error("cannot open scene %d", scene_id);
                break;
            }
            apply_input_mode(scene);
        }

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_EVENT_QUIT:
                running = false;
                break;
            case SDL_EVENT_WILL_ENTER_BACKGROUND:
                g_background = true;
                enter_pause(scene);
                break;
            case SDL_EVENT_DID_ENTER_FOREGROUND:
                g_background = false;
                break;
            case SDL_EVENT_TERMINATING:
                if (scene && scene->module == 1)
                    modules_save_train_scroll(scene);
                running = false;
                break;
            case SDL_EVENT_LOW_MEMORY:
                audio_stop_all();
                break;
            case SDL_EVENT_RENDER_DEVICE_RESET: {
                /* Android can lose the GL context while the app is hidden.
                   SDL textures are no longer valid; rebuild the canvas and
                   reload the current scene from the disc tree. */
                if (canvas)
                    SDL_DestroyTexture(canvas);
                canvas = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                           SDL_TEXTUREACCESS_TARGET, ABC_W, ABC_H);
                apply_canvas_scaling(canvas);
                if (scene) {
                    scene_free(scene);
                    scene = NULL;
                }
                break;
            }
            case SDL_EVENT_FINGER_DOWN: {
                /* Touch gestures are mapped onto the mouse model in
                   src/touch.c (a port addition). */
                if (touch.active || !scene || g_paused)
                    break;
                SDL_Rect dst = fit_rect(window);
                int lx = -1, ly = -1;
                if (!map_touch(window, &dst, ev.tfinger.x, ev.tfinger.y, &lx, &ly))
                    break;
                int pw = 0, ph = 0;
                SDL_GetWindowSizeInPixels(window, &pw, &ph);
                g_touch_input = true;
                touch_down(&touch, scene, ev.tfinger.fingerID, lx, ly,
                           ev.tfinger.x * (float)pw, ev.tfinger.y * (float)ph);
                break;
            }
            case SDL_EVENT_FINGER_MOTION: {
                if (!touch.active || ev.tfinger.fingerID != touch.finger || !scene || g_paused)
                    break;
                SDL_Rect dst = fit_rect(window);
                int lx = -1, ly = -1;
                if (!map_touch(window, &dst, ev.tfinger.x, ev.tfinger.y, &lx, &ly))
                    break;
                int pw = 0, ph = 0;
                SDL_GetWindowSizeInPixels(window, &pw, &ph);
                touch_move(&touch, scene, lx, ly, ev.tfinger.x * (float)pw, ev.tfinger.y * (float)ph);
                break;
            }
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED:
                if (!touch.active || ev.tfinger.fingerID != touch.finger || !scene)
                    break;
                if (g_paused)
                    touch.active = false;
                else
                    touch_up(&touch, scene);
                break;
            case SDL_EVENT_KEY_DOWN:
                /* Port additions (the original is mouse-only, docs/PLAN.md):
                   ESC/Android back, F11 or Alt+Enter fullscreen, F10 scaling,
                   F12 screenshot with a toast, arrows scroll the train. */
                if (ev.key.key == SDLK_ESCAPE || ev.key.key == SDLK_AC_BACK) {
                    app_back(&scene, &scene_id, &hist_n, history, &running);
                } else if (ev.key.key == SDLK_F11 ||
                           ((ev.key.key == SDLK_RETURN ||
                             ev.key.key == SDLK_KP_ENTER) &&
                            (ev.key.mod & SDL_KMOD_ALT))) {
                    if (!ev.key.repeat)
                        toggle_fullscreen(window);
                } else if (ev.key.key == SDLK_F10 && !ev.key.repeat) {
                    /* Port addition: cycle the scaling mode, remembered. */
                    g_scaling = (Scaling)((g_scaling + 1) % SCALING_COUNT);
                    apply_canvas_scaling(canvas);
                    settings_set("scaling", kScalingName[g_scaling]);
                    scene_toast(scene, kScalingToast[g_scaling], 1500);
                } else if (ev.key.key == SDLK_F12) {
                    scene_toast(scene, "ZAPISANO ZRZUT EKRANU", 1800);
                    scene->print_requested = true;
                } else if (ev.key.key == SDLK_LEFT && scene->module == 1) {
                    scene->scroll -= 120;
                    if (scene->scroll < 0) scene->scroll = 0;
                } else if (ev.key.key == SDLK_RIGHT && scene->module == 1) {
                    scene->scroll += 120;
                }
                break;
            case SDL_EVENT_MOUSE_MOTION: {
                int x, y;
                if (g_paused)
                    break;
                g_touch_input = false;
                scene_set_no_hover(scene, false);
                SDL_Rect dst = fit_rect(window);
                map_mouse(&dst, ev.motion.x, ev.motion.y, &x, &y);
                scene->mouse_x = x;
                scene->mouse_y = y;
                scene_pointer_moved(scene);
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    if (g_paused)
                        break;
                    int x, y;
                    SDL_Rect dst = fit_rect(window);
                    map_mouse(&dst, ev.button.x, ev.button.y, &x, &y);
                    scene->mouse_x = x;
                    scene->mouse_y = y;
                    scene_mouse_down(scene, x, y);
                    scene_click(scene, x, y);
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (ev.button.button == SDL_BUTTON_LEFT && !g_paused) {
                    int x, y;
                    SDL_Rect dst = fit_rect(window);
                    map_mouse(&dst, ev.button.x, ev.button.y, &x, &y);
                    scene_mouse_up(scene, x, y);
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (scene->module == 1) {
                    scene->scroll += (int)(ev.wheel.y * 60);
                    if (scene->scroll < 0) scene->scroll = 0;
                }
                break;
            default:
                break;
            }
            /* ESC/back (app_back) and a render reset free the scene; the
               next frame loads the new one before any further event, update
               or drawing touches it. */
            if (!scene)
                break;
        }
        if (!scene)
            continue;

        uint64_t now = SDL_GetTicksNS();
        float dt = (float)(now - last) / 1e9f;
        last = now;
        if (dt > 0.1f)
            dt = 0.1f;

        if (platform_audio_focus_lost()) {
            if (!g_paused)
                enter_pause(scene);
        } else if (!g_background && g_paused) {
            leave_pause(scene);
        }
        if (!g_paused) {
            touch_update(&touch, scene);
            scene_update(scene, dt);
        }
        audio_tick();

        /* Draw to the logical 640x480 canvas. */
        SDL_SetRenderTarget(renderer, canvas);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        scene_render(scene);

        if (scene->print_requested) {
            char *out = screenshot_path(scene->id, "print");
            bool ok = save_png(renderer, out);
            if (ok) {
                platform_share_file(out);
                scene_toast(scene, "ZAPISANO OBRAZ DO PLIKU PNG", 2200);
            } else
                scene_toast(scene, "NIE UDALO SIE ZAPISAC OBRAZU", 2200);
            scene->print_requested = false;
        }
        /* Custom cursors go into the picture after the export above, so
           saved pictures and screenshots never contain the cursor. */
        scene_render_cursor(scene);

        /* Present with aspect-preserving letterbox. */
        SDL_SetRenderTarget(renderer, NULL);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_Rect dst = fit_rect(window);
        SDL_RenderTexture(renderer, canvas, NULL, &(SDL_FRect){(float)dst.x, (float)dst.y,
                                                               (float)dst.w, (float)dst.h});
        SDL_RenderPresent(renderer);

        if (scene->request_pending) {
            int next = scene->request_id;
            scene->request_pending = false;
            if (next == 9999) {
                running = false;
            } else if (next > 0) {
                if (hist_n < 64)
                    history[hist_n++] = scene->id;
                scene_free(scene);
                scene = NULL;
                scene_id = next;
            }
        }

        /* ~60 fps when vsync is unavailable. */
        uint64_t frame_ns = SDL_GetTicksNS() - now;
        if (frame_ns < 16000000ull)
            SDL_DelayNS(16000000ull - frame_ns);
    }

    if (scene)
        scene_free(scene);
    scene_shutdown_cursors();
    audio_music_stop();
    audio_shutdown();
    SDL_DestroyTexture(canvas);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
