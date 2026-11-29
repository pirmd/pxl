#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "color.h"
#include "fuzz_rng.h"

static void
run_one(pxl_t c) {
    pxl_t roundtrip = pxl_argb(pxl_a(c), pxl_r(c), pxl_g(c), pxl_b(c));

    if (roundtrip != c) {
        fprintf(stderr, "BUG: color round-trip mismatch: 0x%08x -> 0x%08x\n",
                        c, roundtrip);
        abort();
    }
}

int
main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        pxl_t c;
        if (fread(&c, 1, sizeof(c), stdin) < sizeof(c)) return 0;
        run_one(c);
        return 0;
    }

    uint32_t seed = (argc > 1) ? (uint32_t)strtoul(argv[1], NULL, 0) : 1u;
    long iters = (argc > 2) ? strtol(argv[2], NULL, 0) : 1024;
    if (iters < 1) iters = 1;
    fuzz_rng_state = seed ? seed : 1u;
    for (long i = 0; i < iters; i++)
        run_one(fuzz_rnd());
    printf("fuzz_color_roundtrip: %ld iterations OK (seed 0x%08x)\n", iters, seed);
    return 0;
}
