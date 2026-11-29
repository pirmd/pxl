#ifndef FUZZ_RNG_H
#define FUZZ_RNG_H

#include <stdint.h>

/* Shared xorshift32 PRNG for the harnesses' default mode: identical
 * sequence on every platform for a given seed, so `make fuzz` is
 * reproducible everywhere (unlike awk's rand). */
static uint32_t fuzz_rng_state;

static inline uint32_t
fuzz_rnd(void) {
    fuzz_rng_state ^= fuzz_rng_state << 13;
    fuzz_rng_state ^= fuzz_rng_state >> 17;
    fuzz_rng_state ^= fuzz_rng_state << 5;
    return fuzz_rng_state;
}

static inline int
fuzz_rnd_range(int lo, int hi) {
    return lo + (int)(fuzz_rnd() % (uint32_t)(hi - lo + 1));
}

#endif /* FUZZ_RNG_H */
