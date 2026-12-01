#include "avclock.h"

void avclock_start(AvClock *c, uint64_t now, bool has_audio)
{
    *c = (AvClock){0};
    c->follow_audio = has_audio;
    c->base_wall = now;
    c->last_pos = -1;
    c->last_pos_wall = now;
}

double avclock_time(AvClock *c, uint64_t now, int64_t audio_pos_ms, int latency_ms)
{
    if (c->paused)
        return c->last_t;
    if (latency_ms < 0)
        latency_ms = 0;
    double t;
    if (c->follow_audio && audio_pos_ms >= 0) {
        if (audio_pos_ms != c->last_pos) {
            c->last_pos = audio_pos_ms;
            c->last_pos_wall = now;
        }
        uint64_t since = now - c->last_pos_wall;
        if (since > (uint64_t)latency_ms)
            since = (uint64_t)latency_ms;
        t = (double)audio_pos_ms - (double)latency_ms + (double)since;
        if (t < 0.0)
            t = 0.0;
        if (t < c->last_t)
            t = c->last_t;
        /* Where the game clock takes over if the soundtrack stops now. */
        c->base_ms = t;
        c->base_wall = now;
    } else {
        c->follow_audio = false;
        t = c->base_ms + (double)(now - c->base_wall);
        if (t < c->last_t)
            t = c->last_t;
    }
    c->last_t = t;
    return t;
}

void avclock_pause(AvClock *c, uint64_t now)
{
    (void)now;
    c->paused = true;
}

void avclock_resume(AvClock *c, uint64_t now)
{
    if (!c->paused)
        return;
    c->paused = false;
    c->base_ms = c->last_t;
    c->base_wall = now;
    c->last_pos_wall = now;
}
