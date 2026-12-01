#include "rng.h"

/*
 * 线性同余发生器（LCG）：X_{n+1} = (a * X_n + c) mod 2^32
 * 参数取自 Numerical Recipes（a = 1664525, c = 1013904223），周期为 2^32。
 */
uint32_t rng_next(uint32_t *state)
{
    *state = (uint32_t)((uint64_t)*state * UINT64_C(1664525) + UINT64_C(1013904223));
    return *state;
}

size_t rng_range(uint32_t *state, size_t bound)
{
    if (bound == 0) {
        return 0;
    }
    /* 取高 16 位可以避免 LCG 低位周期较短的问题。 */
    return (size_t)((rng_next(state) >> 16) % (uint32_t)bound);
}

int rng_percent(uint32_t *state)
{
    return (int)rng_range(state, 100) + 1;
}
