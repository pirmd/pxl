#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"
#include "fuzz_rng.h"

/* Minimal synthetic monospace font: pxl_text_bounds only reads
 * bitmask.width/glyph_height/tracking/leading and (if non-NULL) the
 * per-glyph arrays - it never dereferences bitmask.data. Covers the full
 * Unicode range so pxl_writer_find_glyph always succeeds without needing
 * the real 8x8 font asset. */
static const uint8_t dummy_glyph_row = 0;
static const pxl_bitmask_t fuzz_bitmask = {
    .data   = &dummy_glyph_row,
    .width  = 8,
    .height = 8,
    .stride = 1,
};
static const pxl_font_t fuzz_font = {
    .bitmask       = fuzz_bitmask,
    .rune_start    = 0,
    .rune_end      = 0x10FFFF,
    .fallback_rune = 0,
    .tracking      = 1,
    .leading       = 10,
    .glyph_height  = 8,
    /* glyph_widths/advances/offsets left NULL: metrics fall back to
     * bitmask.width and 0, exactly the monospace path pxl_font_glyph_metrics
     * documents. */
};

/* pxl_text_bounds accumulates width += advance + tracking per rune with
 * no overflow check: a long/repetitive input can wrap it negative. */
static void
run_one(const uint8_t *seed, size_t seed_len, long repeat) {
    if (seed_len == 0 || repeat < 1) return;

    /* Amplify: build a large NUL-terminated string by repeating the seed.
     * Byte-level mutation tools rarely produce multi-GB files on their
     * own, so this is how we reach the iteration counts needed to stress
     * an accumulator loop instead of relying on the mutator alone. */
    size_t total = seed_len * (size_t)repeat;
    char *buf = malloc(total + 1);
    if (!buf) return;
    for (long i = 0; i < repeat; i++) {
        memcpy(buf + (size_t)i * seed_len, seed, seed_len);
    }
    buf[total] = '\0';

    const pxl_font_t *fonts[] = { &fuzz_font };
    pxl_writer_t w;
    pxl_writer_init(&w, fonts, 1);

    pxl_rect_t b = pxl_text_bounds(&w, buf);

    /* The actual bug class we're hunting: silent wraparound. A well-formed
     * bounds rect must never be negative. */
    if (b.w < 0 || b.h < 0) {
        fprintf(stderr, "BUG: pxl_text_bounds returned negative bounds "
                        "w=%d h=%d (seed_len=%zu repeat=%ld total_len=%zu)\n",
                        b.w, b.h, seed_len, repeat, total);
        abort();
    }

    free(buf);
}

/* Auto mode amplification: repeat each generated seed this many times to
 * stress the width accumulator with long strings. */
#define AUTO_REPEAT 100000L

int
main(int argc, char **argv) {
    uint8_t seed[8192];

    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        size_t seed_len = fread(seed, 1, sizeof(seed), stdin);
        long repeat = 1;
        const char *repeat_env = getenv("REPEAT");
        if (repeat_env) repeat = strtol(repeat_env, NULL, 10);
        if (repeat < 1) repeat = 1;
        run_one(seed, seed_len, repeat);
        return 0;
    }

    uint32_t s = (argc > 1) ? (uint32_t)strtoul(argv[1], NULL, 0) : 1u;
    long iters = (argc > 2) ? strtol(argv[2], NULL, 0) : 64;
    if (iters < 1) iters = 1;
    fuzz_rng_state = s ? s : 1u;
    for (long i = 0; i < iters; i++) {
        size_t seed_len = 1 + fuzz_rnd() % 2048;
        for (size_t j = 0; j < seed_len; j++)
            seed[j] = (uint8_t)fuzz_rnd();
        run_one(seed, seed_len, AUTO_REPEAT);
    }
    printf("fuzz_text_bounds: %ld iterations OK (seed 0x%08x)\n", iters, s);
    return 0;
}
