#include "clock.h"

#include <SDL3/SDL.h>

static bool virtual_clock = false;
static uint64_t virtual_now = 0;

uint64_t clock_ms(void)
{
    return virtual_clock ? virtual_now : SDL_GetTicks();
}

void clock_use_virtual(uint64_t start_ms)
{
    virtual_clock = true;
    virtual_now = start_ms;
}

bool clock_is_virtual(void)
{
    return virtual_clock;
}

void clock_advance(uint64_t ms)
{
    virtual_now += ms;
}
