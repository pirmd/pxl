#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "geom.h"
#include "fuzz_rng.h"

static void
run_one(const uint8_t *buf, uint32_t seed, long iter) {
    pxl_rect_t in, bounds;
    pxl_span_t sin, sbounds;
    memcpy(&in,     buf,                      sizeof(pxl_rect_t));
    memcpy(&bounds, buf + sizeof(pxl_rect_t), sizeof(pxl_rect_t));
    memcpy(&sin,     buf + 2 * sizeof(pxl_rect_t),          sizeof(pxl_span_t));
    memcpy(&sbounds, buf + 2 * sizeof(pxl_rect_t) + sizeof(pxl_span_t),
           sizeof(pxl_span_t));

    /* Domain enforced by the asserts of pxl_clip_rect/pxl_clip_span
     * (debug): w/h >= 0, every edge x+w / y+h and the resulting w/h
     * must fit in an int. Computed in int64_t here so this filter itself
     * never overflows; inputs outside the domain are programmer errors
     * and are skipped before calling the library. */
    if (in.w < 0 || in.h < 0 || bounds.w < 0 || bounds.h < 0) return;
    int64_t in_xw = (int64_t)in.x + in.w,   in_yh = (int64_t)in.y + in.h;
    int64_t b_xw  = (int64_t)bounds.x + bounds.w, b_yh = (int64_t)bounds.y + bounds.h;
    if (in_xw < INT_MIN || in_xw > INT_MAX || b_xw < INT_MIN || b_xw > INT_MAX ||
        in_yh < INT_MIN || in_yh > INT_MAX || b_yh < INT_MIN || b_yh > INT_MAX)
        return;
    int64_t ox = in.x > bounds.x ? in.x : bounds.x;
    int64_t oy = in.y > bounds.y ? in.y : bounds.y;
    int64_t ow = (in_xw < b_xw ? in_xw : b_xw) - ox;
    int64_t oh = (in_yh < b_yh ? in_yh : b_yh) - oy;
    if (ow < INT_MIN || ow > INT_MAX || oh < INT_MIN || oh > INT_MAX) return;

    pxl_rect_t out = pxl_clip_rect(in, bounds);

    if (!pxl_rect_is_empty(out)) {
        if (out.w <= 0 || out.h <= 0) {
            fprintf(stderr, "BUG: clip_rect returned non-empty rect with "
                            "non-positive size out=(%d,%d,%d,%d)\n",
                            out.x, out.y, out.w, out.h);
            abort();
        }
        if ((int64_t)out.x < in.x || (int64_t)out.y < in.y ||
            (int64_t)out.x + out.w > in_xw || (int64_t)out.y + out.h > in_yh) {
            fprintf(stderr, "BUG: clip result not contained in `in` rect: "
                            "in=(%d,%d,%d,%d) out=(%d,%d,%d,%d)\n",
                            in.x, in.y, in.w, in.h, out.x, out.y, out.w, out.h);
            abort();
        }
        if ((int64_t)out.x < bounds.x || (int64_t)out.y < bounds.y ||
            (int64_t)out.x + out.w > b_xw || (int64_t)out.y + out.h > b_yh) {
            fprintf(stderr, "BUG: clip result not contained in `bounds` rect: "
                            "bounds=(%d,%d,%d,%d) out=(%d,%d,%d,%d)\n",
                            bounds.x, bounds.y, bounds.w, bounds.h, out.x, out.y, out.w, out.h);
            abort();
        }
    }

    /* Same domain for spans. */
    if (sin.w < 0 || sbounds.w < 0) return;
    int64_t sin_xw = (int64_t)sin.x + sin.w;
    int64_t sb_xw  = (int64_t)sbounds.x + sbounds.w;
    if (sin_xw < INT_MIN || sin_xw > INT_MAX ||
        sb_xw < INT_MIN || sb_xw > INT_MAX)
        return;
    int64_t sox = sin.x > sbounds.x ? sin.x : sbounds.x;
    int64_t sow = (sin_xw < sb_xw ? sin_xw : sb_xw) - sox;
    if (sow < INT_MIN || sow > INT_MAX) return;

    pxl_span_t sout = pxl_clip_span(sin, sbounds);

    if (sout.w > 0) {
        if ((int64_t)sout.x < sin.x || (int64_t)sout.x < sbounds.x ||
            (int64_t)sout.x + sout.w > sin_xw ||
            (int64_t)sout.x + sout.w > sb_xw) {
            fprintf(stderr, "BUG: clip_span result not contained in inputs: "
                            "in=(%d,%d) bounds=(%d,%d) out=(%d,%d) "
                            "(seed 0x%08x iter %ld)\n",
                            sin.x, sin.w, sbounds.x, sbounds.w,
                            sout.x, sout.w, seed, iter);
            abort();
        }
    }
}

int
main(int argc, char **argv) {
    /* stdin mode: one iteration = 48 raw bytes = 2 rects + 2 spans */
    uint8_t buf[2 * sizeof(pxl_rect_t) + 2 * sizeof(pxl_span_t)];

    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        size_t n = fread(buf, 1, sizeof(buf), stdin);
        if (n < sizeof(buf)) return 0;  /* not enough bytes for the inputs */
        run_one(buf, 0, 0);
        return 0;
    }

    uint32_t seed = (argc > 1) ? (uint32_t)strtoul(argv[1], NULL, 0) : 1u;
    long iters = (argc > 2) ? strtol(argv[2], NULL, 0) : 256;
    if (iters < 1) iters = 1;
    fuzz_rng_state = seed ? seed : 1u;
    for (long i = 0; i < iters; i++) {
        for (size_t j = 0; j < sizeof(buf); j++)
            buf[j] = (uint8_t)fuzz_rnd();
        run_one(buf, seed, i);
    }
    printf("fuzz_clip_rect: %ld iterations OK (seed 0x%08x)\n", iters, seed);
    return 0;
}
