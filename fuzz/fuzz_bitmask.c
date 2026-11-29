#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bitmask.h"
#include "blit.h"
#include "canvas.h"
#include "geom.h"
#include "fuzz_rng.h"

#define DW 64               /* destination buffer width  */
#define DH 64               /* destination buffer height */
#define DSTRIDE 64          /* == pxl_calc_stride(DW)    */
#define CANARY 64           /* canary pixels on each side */

#define BMW_MAX 40          /* bitmask max width  (bits) */
#define BMH_MAX 40          /* bitmask max height (rows) */
#define BSTRIDE_MAX ((BMW_MAX + 7) / 8)
#define BCANARY 32          /* canary bytes on each side of bitmask data */

#define CANARY_PAT 0xCAFEBABEu
#define FILL_PAT   0xDEADBEEFu

static pxl_t raw[DSTRIDE * DH + 2 * CANARY];
static pxl_t snap[DSTRIDE * DH];
static uint8_t bm_raw[BCANARY + BSTRIDE_MAX * BMH_MAX + BCANARY];
static uint8_t bm_snap[sizeof(bm_raw)];

static pxl_buf_t dest;
static pxl_bitmask_t bm;
static pxl_canvas_t cnv;

static void
check_canary(uint32_t seed, long iter, int op) {
    for (int i = 0; i < CANARY; i++) {
        if (raw[i] != CANARY_PAT ||
            raw[CANARY + DSTRIDE * DH + i] != CANARY_PAT) {
            fprintf(stderr, "BUG: dest canary smashed after op %d "
                            "(seed 0x%08x iter %ld)\n", op, seed, iter);
            abort();
        }
    }
    if (memcmp(bm_raw, bm_snap, sizeof(bm_raw)) != 0) {
        fprintf(stderr, "BUG: bitmask data modified after op %d "
                        "(seed 0x%08x iter %ld)\n", op, seed, iter);
        abort();
    }
}

/* Invariant: no pixel outside the scissor may change. */
static void
check_scissor_invariant(uint32_t seed, long iter, int op) {
    for (int y = 0; y < DH; y++) {
        for (int x = 0; x < DW; x++) {
            if (pxl_rect_contains(&cnv.scissor, x, y))
                continue;
            if (dest.data[x + y * DSTRIDE] != snap[x + y * DSTRIDE]) {
                fprintf(stderr, "BUG: pixel (%d,%d) written outside scissor "
                                "(op %d, seed 0x%08x iter %ld)\n",
                        x, y, op, seed, iter);
                abort();
            }
        }
    }
}

static int
bit_at(int sx, int sy) {
    return (bm.data[(size_t)sy * (size_t)bm.stride + (size_t)sx / 8u] >>
            (sx % 8)) & 1;
}

/* Reference for pxl_draw_bitmask: clip dst, src = bm_r + (dst - origin) */
static void
check_bitmask_semantics(pxl_rect_t bm_r, int cnv_x, int cnv_y,
                        uint32_t seed, long iter) {
    cnv_x += cnv.offset_x;
    cnv_y += cnv.offset_y;

    pxl_rect_t dst = pxl_clip_rect(
        (pxl_rect_t){cnv_x, cnv_y, bm_r.w, bm_r.h}, cnv.scissor);
    if (pxl_rect_is_empty(dst))
        return;

    for (int dy = 0; dy < dst.h; dy++) {
        for (int dx = 0; dx < dst.w; dx++) {
            int sx = bm_r.x + (dst.x + dx - cnv_x);
            int sy = bm_r.y + (dst.y + dy - cnv_y);
            pxl_t want = bit_at(sx, sy) ? cnv.color
                                        : snap[(dst.x + dx) + (dst.y + dy) * DSTRIDE];
            pxl_t got  = dest.data[(dst.x + dx) + (dst.y + dy) * DSTRIDE];
            if (got != want) {
                fprintf(stderr, "BUG: draw_bitmask pixel (%d,%d): got 0x%08x "
                                "want 0x%08x (seed 0x%08x iter %ld)\n",
                        dst.x + dx, dst.y + dy, got, want, seed, iter);
                abort();
            }
        }
    }
}

/* Reference for pxl_draw_bitmask_transformed: mirrors its gather loop. */
static void
check_bitmask_transformed_semantics(pxl_rect_t bm_r, int x, int y,
                                    int scale, pxl_flip_t flip,
                                    uint32_t seed, long iter) {
    int ox = x + cnv.offset_x;
    int oy = y + cnv.offset_y;

    pxl_rect_t dst = pxl_clip_rect(
        (pxl_rect_t){ox, oy, bm_r.w * scale, bm_r.h * scale}, cnv.scissor);
    if (pxl_rect_is_empty(dst))
        return;

    bool flip_h = (flip & PXL_FLIP_H) != 0;
    bool flip_v = (flip & PXL_FLIP_V) != 0;

    for (int dy = 0; dy < dst.h; dy++) {
        for (int dx = 0; dx < dst.w; dx++) {
            int dst_x = dst.x + dx, dst_y = dst.y + dy;
            int rel_x = dst_x - ox;
            int rel_y = dst_y - oy;
            int sx = flip_h ? bm_r.x + bm_r.w - 1 - rel_x / scale
                            : bm_r.x + rel_x / scale;
            int sy = flip_v ? bm_r.y + bm_r.h - 1 - rel_y / scale
                            : bm_r.y + rel_y / scale;
            pxl_t want = bit_at(sx, sy) ? cnv.color
                                        : snap[dst_x + dst_y * DSTRIDE];
            pxl_t got  = dest.data[dst_x + dst_y * DSTRIDE];
            if (got != want) {
                fprintf(stderr, "BUG: draw_bitmask_transformed pixel (%d,%d): "
                                "got 0x%08x want 0x%08x (seed 0x%08x iter %ld)\n",
                        dst_x, dst_y, got, want, seed, iter);
                abort();
            }
        }
    }
}

/* Random sub-rect of the bitmask, possibly empty and possibly starting
 * at a non-byte-aligned x (exercises the partial-byte paths). */
static pxl_rect_t
rnd_bm_rect(void) {
    pxl_rect_t r;
    r.x = fuzz_rnd_range(0, bm.width);
    r.y = fuzz_rnd_range(0, bm.height);
    r.w = fuzz_rnd_range(0, bm.width - r.x);
    r.h = fuzz_rnd_range(0, bm.height - r.y);
    return r;
}

static void
run_op(int op, uint32_t seed, long iter) {
    if (getenv("FUZZ_DEBUG"))
        fprintf(stderr, "iter %ld op %d\n", iter, op);
    memcpy(snap, dest.data, sizeof(snap));
    memcpy(bm_snap, bm_raw, sizeof(bm_snap));

    switch (op) {
    case 0: {
        pxl_rect_t r = rnd_bm_rect();
        int x = fuzz_rnd_range(-80, DW + 80);
        int y = fuzz_rnd_range(-80, DH + 80);
        pxl_draw_bitmask(&cnv, &bm, r, x, y);
        check_bitmask_semantics(r, x, y, seed, iter);
        break;
    }
    case 1: {
        pxl_rect_t r = rnd_bm_rect();
        int x = fuzz_rnd_range(-80, DW + 80);
        int y = fuzz_rnd_range(-80, DH + 80);
        int scale = fuzz_rnd_range(1, 8);
        pxl_flip_t flip = (pxl_flip_t)(fuzz_rnd() % 4u);
        pxl_draw_bitmask_transformed(&cnv, &bm, r, x, y, scale, flip);
        check_bitmask_transformed_semantics(r, x, y, scale, flip, seed, iter);
        break;
    }
    default:
        pxl_canvas_clear(&cnv);
        break;
    }

    check_canary(seed, iter, op);
    check_scissor_invariant(seed, iter, op);
}

static void
run_iters(uint32_t seed, long iters) {
    fuzz_rng_state = seed ? seed : 1u;

    dest.data   = raw + CANARY;
    dest.width  = DW;
    dest.height = DH;
    dest.stride = DSTRIDE;

    bm.data = bm_raw + BCANARY;

    for (long it = 0; it < iters; it++) {
        for (int i = 0; i < DSTRIDE * DH + 2 * CANARY; i++)
            raw[i] = (i < CANARY || i >= CANARY + DSTRIDE * DH)
                         ? CANARY_PAT : FILL_PAT;
        for (size_t i = 0; i < sizeof(bm_raw); i++)
            bm_raw[i] = (uint8_t)fuzz_rnd();

        bm.width  = fuzz_rnd_range(1, BMW_MAX);
        bm.height = fuzz_rnd_range(1, BMH_MAX);
        bm.stride = (bm.width + 7) / 8;

        pxl_canvas_init(&cnv, &dest);
        pxl_canvas_set_scissor(&cnv,
                               fuzz_rnd_range(-20, DW), fuzz_rnd_range(-20, DH),
                               fuzz_rnd_range(0, DW + 40), fuzz_rnd_range(0, DH + 40));
        pxl_canvas_set_offset(&cnv, fuzz_rnd_range(-32, 32), fuzz_rnd_range(-32, 32));
        pxl_canvas_set_color(&cnv, fuzz_rnd());

        run_op(fuzz_rnd_range(0, 1), seed, it);
    }
}

int
main(int argc, char **argv) {
    uint32_t seed = 0xC0FFEEu;
    long iters = 20000;

    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        /* stdin mode: up to 4 bytes from stdin seed the PRNG */
        uint8_t buf[4] = {0};
        size_t n = fread(buf, 1, sizeof(buf), stdin);
        (void)n;
        memcpy(&seed, buf, sizeof(seed));
        iters = 512;
    } else {
        if (argc > 1) seed = (uint32_t)strtoul(argv[1], NULL, 0);
        if (argc > 2) iters = strtol(argv[2], NULL, 0);
    }
    if (iters < 1) iters = 1;

    run_iters(seed, iters);
    printf("fuzz_bitmask: %ld iterations OK (seed 0x%08x)\n", iters, seed);
    return 0;
}
