#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "text.h"
#include "fuzz_rng.h"

/* One fuzz iteration: NUL-terminate the input and walk it exactly the way
 * pxl_draw_text() does, decoding rune by rune until exhausted.
 *
 * We NUL-terminate in the harness (not in library code) because
 * pxl_utf8_decode()'s contract assumes a NUL-terminated C string, same as
 * its real caller pxl_draw_text(). This mirrors real usage rather than
 * inventing a new calling convention just for the fuzzer.
 */
static void
run_one(const uint8_t *data, size_t len) {
    char *buf = malloc(len + 1);
    if (!buf) return;
    memcpy(buf, data, len);
    buf[len] = '\0';

    const char *p = buf;
    while (*p) {
        uint32_t cp;
        int consumed = pxl_utf8_decode(p, &cp);
        /* consumed must always be >= 1, or we'd spin forever on malformed
         * input - that itself would be a bug worth catching. */
        if (consumed <= 0) {
            fprintf(stderr, "BUG: pxl_utf8_decode returned %d (non-progressing)\n", consumed);
            abort();
        }
        p += consumed;
    }

    free(buf);
}

/* `stdin` arg = engine mode (zzuf/AFL): one input from stdin, one run.
 * No args: generate inputs internally with the default seed/iters. */
int
main(int argc, char **argv) {
    uint8_t buf[65536];

    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        size_t n = fread(buf, 1, sizeof(buf), stdin);
        run_one(buf, n);
        return 0;
    }

    uint32_t seed = (argc > 1) ? (uint32_t)strtoul(argv[1], NULL, 0) : 1u;
    long iters = (argc > 2) ? strtol(argv[2], NULL, 0) : 64;
    if (iters < 1) iters = 1;
    fuzz_rng_state = seed ? seed : 1u;
    for (long i = 0; i < iters; i++) {
        size_t len = 1 + fuzz_rnd() % 4096;
        for (size_t j = 0; j < len; j++)
            buf[j] = (uint8_t)fuzz_rnd();
        run_one(buf, len);
    }
    printf("fuzz_utf8: %ld iterations OK (seed 0x%08x)\n", iters, seed);
    return 0;
}
