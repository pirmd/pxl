#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "geom.h"
#include "layout.h"
#include "fuzz_rng.h"

static int
bad(const char *what, uint32_t seed, long iter) {
    fprintf(stderr, "BUG: %s (seed 0x%08x iter %ld)\n", what, seed, iter);
    abort();
}

static void
check_align(pxl_rect_t r, pxl_rect_t c, int align, uint32_t seed, long iter) {
    int64_t exp_x = r.x;
    if (align & PXL_ALIGN_LEFT)
        exp_x = c.x;
    else if (align & PXL_ALIGN_H_CENTER)
        exp_x = (int64_t)c.x + ((int64_t)c.w - r.w) / 2;
    else if (align & PXL_ALIGN_RIGHT)
        exp_x = (int64_t)c.x + c.w - r.w;

    int64_t exp_y = r.y;
    if (align & PXL_ALIGN_TOP)
        exp_y = c.y;
    else if (align & PXL_ALIGN_V_CENTER)
        exp_y = (int64_t)c.y + ((int64_t)c.h - r.h) / 2;
    else if (align & PXL_ALIGN_BOTTOM)
        exp_y = (int64_t)c.y + c.h - r.h;

    /* Outside the assert-enforced domain (align_rect computes in int64_t
     * and asserts the result fits in an int): skip before calling. */
    if (exp_x < INT_MIN || exp_x > INT_MAX ||
        exp_y < INT_MIN || exp_y > INT_MAX)
        return;

    pxl_rect_t out = pxl_align_rect(r, c, (pxl_align_t)align);

    if (out.w != r.w || out.h != r.h)
        bad("align_rect changed size", seed, iter);
    if (out.x != exp_x || out.y != exp_y)
        bad("align_rect position mismatch", seed, iter);
}

static void
check_split(pxl_rect_t r, int d, int side, uint32_t seed, long iter) {
    pxl_rect_t orig = r;
    pxl_rect_t out = pxl_split_rect(&r, d, (pxl_side_t)side);

    int64_t ow = 0, oh = 0;   /* expected out size per side */
    switch (side) {
    case PXL_SIDE_LEFT:
    case PXL_SIDE_RIGHT:
        ow = (d > orig.w) ? orig.w : d;
        break;
    case PXL_SIDE_TOP:
    case PXL_SIDE_BOTTOM:
        oh = (d > orig.h) ? orig.h : d;
        break;
    default:
        if (out.x != orig.x || out.y != orig.y || out.w != orig.w ||
            out.h != orig.h || r.x != orig.x || r.y != orig.y ||
            r.w != orig.w || r.h != orig.h)
            bad("split_rect mutated rect for unknown side", seed, iter);
        return;
    }

    int64_t exp_ox = orig.x, exp_oy = orig.y;   /* expected out origin */
    int64_t exp_rx = orig.x, exp_ry = orig.y;   /* expected mutated r */
    int64_t exp_rw = orig.w, exp_rh = orig.h;
    switch (side) {
    case PXL_SIDE_LEFT:
        exp_ox = orig.x; exp_oy = orig.y; exp_rx = orig.x + ow;
        exp_rw = orig.w - ow;
        break;
    case PXL_SIDE_RIGHT:
        exp_ox = (int64_t)orig.x + orig.w - ow; exp_oy = orig.y;
        exp_rw = orig.w - ow;
        break;
    case PXL_SIDE_TOP:
        exp_oy = orig.y; exp_ox = orig.x; exp_ry = orig.y + oh;
        exp_rh = orig.h - oh;
        break;
    case PXL_SIDE_BOTTOM:
        exp_oy = (int64_t)orig.y + orig.h - oh; exp_ox = orig.x;
        exp_rh = orig.h - oh;
        break;
    }

    if ((int64_t)out.x != exp_ox || (int64_t)out.y != exp_oy ||
        (int64_t)out.w != ow || (int64_t)out.h != oh ||
        (int64_t)r.x != exp_rx || (int64_t)r.y != exp_ry ||
        (int64_t)r.w != exp_rw || (int64_t)r.h != exp_rh)
        bad("split_rect partition mismatch", seed, iter);
}

static void
check_pad(pxl_rect_t r, int pad_w, int pad_h, uint32_t seed, long iter) {
    int64_t ow = (int64_t)r.w - 2 * (int64_t)pad_w;
    int64_t oh = (int64_t)r.h - 2 * (int64_t)pad_h;
    int64_t exp_x, exp_y, exp_w, exp_h;

    if (ow > 0) { exp_w = ow; exp_x = (int64_t)r.x + pad_w; }
    else        { exp_w = 0;  exp_x = (int64_t)r.x + r.w / 2; }
    if (oh > 0) { exp_h = oh; exp_y = (int64_t)r.y + pad_h; }
    else        { exp_h = 0;  exp_y = (int64_t)r.y + r.h / 2; }

    /* Outside the assert-enforced domain (int64 result must fit int):
     * skip before calling. */
    if (exp_x < INT_MIN || exp_x > INT_MAX || exp_y < INT_MIN ||
        exp_y > INT_MAX ||
        (ow > 0 && ow > INT_MAX) || (oh > 0 && oh > INT_MAX))
        return;

    pxl_rect_t out = pxl_pad_rect(r, pad_w, pad_h);

    if ((int64_t)out.x != exp_x || (int64_t)out.y != exp_y ||
        (int64_t)out.w != exp_w || (int64_t)out.h != exp_h)
        bad("pad_rect mismatch", seed, iter);
}

static void
run_one(const uint8_t *buf, uint32_t seed, long iter) {
    pxl_rect_t r, container;
    int32_t d, side, align, pad_w, pad_h;
    memcpy(&r,         buf,                        sizeof(r));
    memcpy(&container, buf + sizeof(r),             sizeof(container));
    memcpy(&d,         buf + 32,                    sizeof(d));
    memcpy(&side,      buf + 36,                    sizeof(side));
    memcpy(&align,     buf + 40,                    sizeof(align));
    memcpy(&pad_w,     buf + 44,                    sizeof(pad_w));
    memcpy(&pad_h,     buf + 48,                    sizeof(pad_h));

    /* Filter only the assert-enforced preconditions (programmer errors):
     * x <= INT_MAX - w / y <= INT_MAX - h per rect, d >= 0,
     * pad <= INT_MAX/2. Extreme w/h and very negative pads are NOT
     * filtered: the asserts do not cover the intermediate sums
     * (container.w - r.w, r.w - 2*pad_w), so those must be caught here. */
    int x_ok = (int64_t)r.x + r.w <= INT_MAX && (int64_t)r.y + r.h <= INT_MAX &&
               (int64_t)container.x + container.w <= INT_MAX &&
               (int64_t)container.y + container.h <= INT_MAX;

    if (x_ok)
        check_align(r, container, align, seed, iter);
    if (x_ok && d >= 0)
        check_split(r, d, side, seed, iter);
    if (x_ok && pad_w <= INT_MAX / 2 && pad_h <= INT_MAX / 2)
        check_pad(r, pad_w, pad_h, seed, iter);
}

int
main(int argc, char **argv) {
    /* stdin mode: 52 raw bytes = r(16) container(16) + int32 d, side,
     * align, pad_w, pad_h */
    uint8_t buf[52];

    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        size_t n = fread(buf, 1, sizeof(buf), stdin);
        if (n < sizeof(buf)) return 0;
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
    printf("fuzz_layout: %ld iterations OK (seed 0x%08x)\n", iters, seed);
    return 0;
}
