#include "rng.h"

static uint32_t state = 0x12345678u;

void rng_seed(uint32_t seed)
{
    state = seed ? seed : 0x12345678u;   /* xorshift must not be zero */
}

static uint32_t next(void)
{
    uint32_t x = state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return x;
}

uint32_t rng_below(uint32_t n)
{
    /* Multiply-shift: unbiased enough for playlist choices, no division. */
    return (uint32_t)(((uint64_t)next() * n) >> 32);
}
