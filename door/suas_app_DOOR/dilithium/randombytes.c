#include "randombytes.h"

// SIMPLE LCG RNG — NOT SECURE — FOR DEMO ONLY
static uint32_t rng_state = 1;

static uint32_t lcg_rand(void) {
    rng_state = rng_state * 1103515245u + 12345u;
    return rng_state;
}

void randombytes(uint8_t *output, size_t n) {
    for (size_t i = 0; i < n; i++) {
        output[i] = (uint8_t)(lcg_rand() >> 24);
    }
}
