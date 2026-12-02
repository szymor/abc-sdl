#ifndef ABC_SCENE_H
#define ABC_SCENE_H

#include "audio.h"
#include "dfm.h"
#include "video.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

#define ABC_W 640
#define ABC_H 480

typedef enum {
    CC_UNKNOWN = 0,
    CC_IMAGE,
    CC_ZAMIEN,
    CC_WYSUN,
    CC_HOTSPOT,
    CC_ANIM,
    CC_MAPOW,
    CC_MAPOWANIE,
    CC_TLO_MAPOWANIE,
    CC_EKRAN,
    CC_CHECK,
    CC_CURSORS,
    CC_WAVE,
    CC_MIDI,
    CC_MEDIA,
    CC_LABIRYNT,
    CC_PRZESUN,
    CC_TIMER
} CompClass;

typedef enum { ST_NORMAL = 0, ST_ABNORMAL, ST_SPECIAL } CompState;

typedef struct Comp {
    DfmComponent *src;
    char name[64];
    CompClass cls;
    int z;

    int left, top, width, height;
    bool visible, visible0, enabled, autosize;
    bool align_client;

    int normal, abnormal, special;
    CompState state;
    bool has_color;
    uint32_t color;

    SDL_Texture *tex;
    int tex_w, tex_h, frame_w, frame_h, frame_count;
    int slot_w, slot_h;

    unsigned char *mask;      /* 1 byte per pixel, 1 = hit */
    int mask_w, mask_h;
    bool mask_shape;          /* mask is a useful silhouette, not a full frame */
    bool mask_mouse, mask_graph;

    bool modal_set;
    int modal_result;
    bool auto_click_exit;
    bool click_to_normal, click_to_abnormal;
    bool move_to_normal, move_to_abnormal;
    bool autoplay_normal, autoplay_abnormal;
    bool wave_stop, wave_auto_click;

    char click_file[300], click_file2[300];
    MIX_Audio *wav_normal, *wav_abnormal;
    MIX_Audio *wav_click, *wav_click2;
    bool click_alt_started, click_alt_second;

    bool is_anim;
    int interval, loop_anim;
    int klatki[64];
    int nklatki;
    int anim_index;
    uint64_t anim_next;
    bool anim_playing;

    int slide_max, slide_speed;
    float slide;              /* TWysunBMP: current downward offset */

    /* VCL Cursor property: index into TLoadCursors (>0), 0 = arrow. */
    bool cursor_set;
    int cursor_num;

    /* Train strip (TPrzesunBMP, ABC.EXE 1010:0b00 MouseMove, 1010:0e82
       timer): wagon hot spots from the _Obl* properties, edge scrolling
       from _MarginesX/_MaxXSpeed. */
    int obl_start, obl_edge, obl_gap, obl_len, obl_thick, obl_count;
    int obl_ntargets;
    int obl_targets[64];
    int margin_x, max_x_speed, timer_interval;
    int train_speed;          /* px per timer tick, positive scrolls towards the start */
    int train_target;         /* scene of the wagon under the last mouse move, 0 = none */
    uint64_t train_next_tick;

    /* Maze */
    int max_speed, entry_x, entry_y;
    unsigned char *collision;
    int col_w, col_h;

    /* Game bookkeeping */
    bool found, placed, selected, hover_lock, correct, disabled;
    bool hover_only;          /* word screen overlay: draw only while hovered */
    bool baked_overlay;       /* clickable sprite already present in tlo */
    /* TZamienBMP paints itself at once on a state change, over its
       z-order neighbours: order of that paint (0 = none since the form
       was drawn) and whether it was ToNormal's DrawBackground. */
    unsigned direct_paint;
    bool direct_paint_bg;
    int placed_by;            /* Skladanka: source part currently in this slot */
    bool hover_wave_pending;
    uint64_t hover_wave_at;
    int home_left, home_top;
    char maphs[8][24];
    int nmaphs;
} Comp;

/* A cursor from the user's ABC.EXE as a texture, drawn into the 640x480
   picture by the port (R5): it scales with the picture. */
typedef struct SceneCursor {
    SDL_Texture *tex;
    int w, h, hot_x, hot_y;
} SceneCursor;

typedef struct Scene {
    int id, module;
    char data_root[1024];
    char addon_root[1024];
    DfmComponent **roots;
    int nroots;
    Comp *comps;
    int ncomps;
    int origin_x, origin_y;

    char music_paths[4][600];
    int nmusic;
    char music_sig[640];

    MIX_Audio *wav_ok, *wav_bad, *wav_select, *wav_default, *wav_count;
    MIX_Audio *wav_count_alarm;
    MIX_Audio *maze_ok, *maze_bad1, *maze_bad2;

    int target_count, found_count;
    bool no_completion;
    bool complete;
    uint64_t complete_at;
    int complete_delay_ms;
    int return_id;
    bool request_pending;
    int request_id;

    bool has_toolbar;
    bool keep_audio_on_leave; /* word-screen entry click: let its WAV cross the change */

    /* Train strip */
    int scroll;
    float scroll_vel;

    uint64_t now;
    uint64_t start_time;
    unsigned direct_paints;   /* counter for Comp.direct_paint */

    /* Colouring book */
    uint32_t *paint_px;
    uint32_t *paint_bg;
    SDL_Texture *paint_tex;
    bool paint_dirty;
    uint32_t palette[16];
    int palette_n;
    int sel_color;
    bool print_requested;

    /* Maze */
    int player_x, player_y;
    bool player_init;

    /* Puzzle / Skladanka / Zgadywanka 3 */
    int selected_idx;
    int selected_group;
    int drag_idx;
    int drag_dx, drag_dy;
    bool drag_moved;

    /* Overlays */
    VideoPlayer *video;
    bool video_fullscreen;
    bool video_stop_music;
    uint64_t video_until;
    char video_label[128];
    SDL_Rect video_rect;
    bool info_overlay;
    uint64_t toast_until;
    char toast[160];

    int mouse_x, mouse_y;
    const SceneCursor *cursor;        /* unused since R3: see scene_render_cursor */
    const DfmValue *cursor_names;     /* TLoadCursors Kursory, NULL if none */
    int cursor_base;                  /* TLoadCursors OdNumeru */
    const SceneCursor *object_cursor; /* TLabirynt _KursorObiekt: the maze letter */
    bool mouse_down;
    /* The input cannot hover (touch).  Port additions for such input: the
       pencils stay raised and hover cues are not spoken.  Every gesture
       (reveal-first taps, drags, targets) is mapped in src/touch.c. */
    bool no_hover;

    /* Labirynt: touch target (kept after the finger lifts). */

    SDL_Renderer *renderer;
} Scene;

Scene *scene_load(SDL_Renderer *r, const char *data_root, const char *addon_root, int id);
char *scene_resolve_asset(Scene *s, const char *win_path);
void scene_free(Scene *s);
void scene_update(Scene *s, float dt);
void scene_render(Scene *s);
bool scene_click(Scene *s, int x, int y);
void scene_mouse_down(Scene *s, int x, int y);
void scene_mouse_up(Scene *s, int x, int y);
/* Click with an explicit hit component (NULL: none), for input mappings
   that choose the component themselves (src/touch.c). */
bool scene_click_hit(Scene *s, int x, int y, Comp *hit);
/* The pointer moved to mouse_x/mouse_y: update hover states now. */
void scene_pointer_moved(Scene *s);
void scene_set_no_hover(Scene *s, bool no_hover);
/* Nearest interactive component within `slop` logical pixels (exact hits
   first, in z-order); -1 if none. */
int scene_hit_near(Scene *s, int x, int y, int slop);
void modules_mouse_down(Scene *s, int x, int y);
void modules_mouse_up(Scene *s, int x, int y);

Comp *scene_find(Scene *s, const char *name);
Comp *scene_find_prefix(Scene *s, const char *prefix);
int scene_hit_index(Scene *s, int x, int y);
Comp *scene_hit(Scene *s, int x, int y);
void comp_rect(Scene *s, Comp *c, SDL_FRect *out);
bool comp_contains(Scene *s, Comp *c, int x, int y);
void comp_play_click(Scene *s, Comp *c);
void comp_set_state(Scene *s, Comp *c, CompState st);
void comp_anim_start(Scene *s, Comp *c, bool show);
void scene_request(Scene *s, int id);
void scene_complete(Scene *s, int delay_ms);
void scene_toast(Scene *s, const char *msg, int ms);
void scene_set_player(Scene *s, int x, int y);
void scene_shutdown_cursors(void);
/* Draw the scene's custom cursor at the pointer into the current target
   (the 640x480 canvas); nothing for the system arrow or touch input. */
void scene_render_cursor(Scene *s);
uint32_t scene_sample_bmp(DfmComponent *src);
SDL_Surface *scene_bmp_surface(DfmValue *v);

/* modules.c */
void modules_setup(Scene *s, const char *data_root);
void modules_update(Scene *s, float dt);
void modules_save_train_scroll(Scene *s);
/* Train hub: is (x, y) on the wagon strip; scroll it to `scroll` (clamped). */
bool modules_train_strip_at(Scene *s, int x, int y);
void modules_train_scroll_to(Scene *s, int scroll);
/* Point the train at the wagon under x,y without a mouse move (touch tap). */
void modules_train_aim(Scene *s, int x, int y);
/* A mouse move reached the scene (after hover). */
void modules_pointer_moved(Scene *s);
/* The maze letter is being carried (TLabirynt abnormal). */
bool modules_maze_held(Scene *s);
bool modules_click(Scene *s, int x, int y, Comp *hit);
void modules_render_overlay(Scene *s);
const char *scene_word_title(int word);

#endif
