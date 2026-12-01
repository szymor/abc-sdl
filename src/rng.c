#include "rng.h"

static uint32_t rand_seed = 0;

void rng_seed(uint32_t seed)
{
    rand_seed = seed;
}

void rng_randomize(int hours, int minutes, int seconds, int hundredths)
{
    uint32_t cx = ((uint32_t)hours & 0xFF) << 8 | ((uint32_t)minutes & 0xFF);
    uint32_t dx = ((uint32_t)seconds & 0xFF) << 8 | ((uint32_t)hundredths & 0xFF);
    rand_seed = dx << 16 | cx;
}

uint32_t rng_below(uint32_t n)
{
    rand_seed = rand_seed * 0x08088405u + 1u;
    return (uint32_t)(((uint64_t)rand_seed * n) >> 32);
}
