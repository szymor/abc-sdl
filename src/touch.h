#ifndef ABC_TOUCH_H
#define ABC_TOUCH_H

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

#include "scene.h"

/* Port addition: touch input mapped onto the original's mouse model
   (PORTING_GUIDELINES §9: conveniences live in the front end, the engine
   keeps the original's input).  A finger has no hover, so the mapping
   synthesises it:
     - letter playground: the first tap on an object that only shows when
       hovered moves the pointer onto it and keeps it there for 5 s (the
       engine shows the hover patch and its cue); a second tap clicks;
     - word-screen overlays that only show on hover stay up 2.5 s after a tap;
     - taps hit the nearest component within 14 px (fingertips are wide);
     - train hub: a drag on the wagon strip scrolls it, a tap clicks;
     - maze: the pointer stays where the finger last was, so the letter keeps
       moving towards that point after the finger lifts; a ring marks it. */

typedef enum { TOUCH_TAP, TOUCH_REVEAL, TOUCH_TRAIN, TOUCH_MAZE } TouchGesture;

typedef struct TouchInput {
    const Scene *scene;     /* state belongs to this scene; reset on change */
    bool active;
    SDL_FingerID finger;
    TouchGesture gesture;
    int lx, ly;             /* last logical point */
    float down_wx, down_wy; /* window pixels at touch-down */
    bool dragged;
    int train_start_x, train_start_scroll;
    uint64_t hold_until;    /* keep the pointer at hold_x/y until then */
    int hold_x, hold_y;
    int revealed;           /* component shown by the last reveal tap, or -1 */
} TouchInput;

void touch_reset(TouchInput *t);
void touch_down(TouchInput *t, Scene *s, SDL_FingerID finger, int lx, int ly, float wx, float wy);
void touch_move(TouchInput *t, Scene *s, int lx, int ly, float wx, float wy);
void touch_up(TouchInput *t, Scene *s);
/* Once per frame: expire pointer holds. */
void touch_update(TouchInput *t, Scene *s);
/* Draw touch aids (the maze target ring) into the current target. */
void touch_render(const TouchInput *t, Scene *s);

#endif
