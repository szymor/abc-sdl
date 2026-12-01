#include "touch.h"

#include <math.h>
#include <stdlib.h>

#include "clock.h"
#include "util.h"

#define TAP_SLOP 14          /* logical px a tap may miss a component by */
#define DRAG_THRESHOLD 12.0f /* window px before a touch counts as a drag */
#define REVEAL_HOLD_MS 5000
#define OVERLAY_HOLD_MS 2500

void touch_reset(TouchInput *t)
{
    *t = (TouchInput){.revealed = -1};
}

static void set_pointer(Scene *s, int x, int y)
{
    s->mouse_x = x;
    s->mouse_y = y;
    scene_pointer_moved(s);
}

static void hold_pointer(TouchInput *t, Scene *s, int x, int y, int ms)
{
    set_pointer(s, x, y);
    t->hold_x = x;
    t->hold_y = y;
    t->hold_until = clock_ms() + (uint64_t)ms;
}

static void adopt_scene(TouchInput *t, Scene *s)
{
    if (t->scene != s) {
        touch_reset(t);
        t->scene = s;
    }
    scene_set_no_hover(s, true);
}

/* A component that only appears when hovered (letter-playground objects):
   hover-driven, at rest in its normal state, and not yet revealed. */
static bool hover_revealed(Scene *s, int idx)
{
    Comp *c = &s->comps[idx];
    return c->move_to_abnormal && c->state == ST_NORMAL && c->normal < 0;
}

void touch_down(TouchInput *t, Scene *s, SDL_FingerID finger, int lx, int ly, float wx, float wy)
{
    adopt_scene(t, s);
    t->active = true;
    t->finger = finger;
    t->lx = lx;
    t->ly = ly;
    t->down_wx = wx;
    t->down_wy = wy;
    t->dragged = false;
    t->gesture = TOUCH_TAP;
    if (modules_train_strip_at(s, lx, ly)) {
        t->gesture = TOUCH_TRAIN;
        t->train_start_x = lx;
        t->train_start_scroll = s->scroll;
        set_pointer(s, -1, -1);   /* no hover: the hub's edge scrolling stays off */
        return;
    }
    if (s->module == 14) {
        t->gesture = TOUCH_MAZE;
        t->hold_until = 0;
        set_pointer(s, lx, ly);
        scene_mouse_down(s, lx, ly);
        return;
    }
    if (s->module == 2) {
        int idx = scene_hit_near(s, lx, ly, TAP_SLOP);
        if (idx >= 0 && idx != t->revealed && hover_revealed(s, idx)) {
            SDL_FRect r;
            comp_rect(s, &s->comps[idx], &r);
            t->gesture = TOUCH_REVEAL;
            t->revealed = idx;
            hold_pointer(t, s, (int)(r.x + r.w / 2), (int)(r.y + r.h / 2), REVEAL_HOLD_MS);
            return;
        }
    }
    set_pointer(s, lx, ly);
    scene_mouse_down(s, lx, ly);
}

void touch_move(TouchInput *t, Scene *s, int lx, int ly, float wx, float wy)
{
    if (!t->active || t->scene != s || t->gesture == TOUCH_REVEAL)
        return;
    float dx = wx - t->down_wx, dy = wy - t->down_wy;
    if (dx * dx + dy * dy > DRAG_THRESHOLD * DRAG_THRESHOLD)
        t->dragged = true;
    t->lx = lx;
    t->ly = ly;
    if (t->gesture == TOUCH_TRAIN)
        modules_train_scroll_to(s, t->train_start_scroll - (lx - t->train_start_x));
    else
        set_pointer(s, lx, ly);   /* drags (puzzle pieces) and the maze target */
}

void touch_up(TouchInput *t, Scene *s)
{
    if (!t->active || t->scene != s)
        return;
    t->active = false;
    int lx = t->lx, ly = t->ly;
    if (getenv("ABC_DEBUG"))
        log_info("touch up %d,%d gesture=%d dragged=%d", lx, ly, (int)t->gesture, (int)t->dragged);
    switch (t->gesture) {
    case TOUCH_REVEAL:
        return;   /* the pointer is held on the revealed object */
    case TOUCH_TRAIN:
        if (!t->dragged) {
            modules_train_aim(s, lx, ly);   /* a tap is not a move: no edge scrolling */
            scene_click(s, lx, ly);
        }
        return;
    case TOUCH_MAZE:
        scene_mouse_up(s, lx, ly);
        return;   /* the pointer stays: the letter keeps heading there */
    case TOUCH_TAP:
        break;
    }
    Comp *hit = NULL;
    if (!t->dragged) {
        int idx = scene_hit_near(s, lx, ly, TAP_SLOP);
        hit = idx >= 0 ? &s->comps[idx] : NULL;
        scene_click_hit(s, lx, ly, hit);
    }
    scene_mouse_up(s, lx, ly);
    t->revealed = -1;
    if (hit && hit->hover_only)
        hold_pointer(t, s, lx, ly, OVERLAY_HOLD_MS);
    else
        set_pointer(s, -1, -1);   /* the finger left: no pointer any more */
}

void touch_update(TouchInput *t, Scene *s)
{
    if (t->scene != s) {
        touch_reset(t);
        return;
    }
    if (t->hold_until && clock_ms() >= t->hold_until) {
        t->hold_until = 0;
        t->revealed = -1;
        if (s->mouse_x == t->hold_x && s->mouse_y == t->hold_y)
            set_pointer(s, -1, -1);
    }
}

void touch_render(const TouchInput *t, Scene *s)
{
    if (t->scene != s || s->module != 14 || !s->no_hover || s->mouse_x < 0)
        return;
    SDL_Renderer *r = s->renderer;
    SDL_FPoint ring[33];
    for (int i = 0; i <= 32; i++) {
        float a = (float)i * 6.2831853f / 32.0f;
        ring[i] = (SDL_FPoint){(float)s->mouse_x + 13.0f * cosf(a), (float)s->mouse_y + 13.0f * sinf(a)};
    }
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    SDL_RenderLines(r, ring, 33);
    SDL_SetRenderDrawColor(r, 255, 230, 60, 255);
    SDL_FRect dot = {(float)s->mouse_x - 3, (float)s->mouse_y - 3, 6, 6};
    SDL_RenderFillRect(r, &dot);
}
