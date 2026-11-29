#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blit.h"
#include "canvas.h"
#include "color.h"
#include "shape.h"
#include "fuzz_rng.h"

#define DW 64               /* destination buffer width  */
#define DH 64               /* destination buffer height */
#define DSTRIDE 64          /* == pxl_calc_stride(DW)    */
#define SW 16               /* source buffer width       */
#define SH 16               /* source buffer height      */
#define CANARY 64           /* canary pixels on each side */

#define CANARY_PAT 0xCAFEBABEu
#define FILL_PAT   0xDEADBEEFu

static pxl_t raw[DSTRIDE * DH + 2 * CANARY];
static pxl_t snap[DSTRIDE * DH];
static pxl_t src_px[SW * SH];

static pxl_buf_t dest;
static pxl_buf_t src;
static pxl_canvas_t cnv;



static void
check_canary(uint32_t seed, long iter, int op) {
    for (int i = 0; i < CANARY; i++) {
        if (raw[i] != CANARY_PAT ||
            raw[CANARY + DSTRIDE * DH + i] != CANARY_PAT) {
            fprintf(stderr, "BUG: canary smashed after op %d "
                            "(seed 0x%08x iter %ld)\n", op, seed, iter);
            abort();
        }
    }
}

/* Invariant: no pixel outside the scissor may change (the canary only
 * covers the buffer edges; this catches in-buffer scissor violations). */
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

/* Verify blit_rect semantics against the pre-op snapshot. */
static void
check_blit_semantics(pxl_rect_t pb_r, int cnv_x, int cnv_y,
                     uint32_t seed, long iter) {
    cnv_x += cnv.offset_x;
    cnv_y += cnv.offset_y;

    pxl_rect_t dst = pxl_clip_rect(
        (pxl_rect_t){cnv_x, cnv_y, pb_r.w, pb_r.h}, cnv.scissor);
    if (pxl_rect_is_empty(dst))
        return;

    for (int dy = 0; dy < dst.h; dy++) {
        for (int dx = 0; dx < dst.w; dx++) {
            int sx = pb_r.x + (dst.x + dx - cnv_x);
            int sy = pb_r.y + (dst.y + dy - cnv_y);
            pxl_t s = src_px[sx + sy * SW];
            pxl_t want = (pxl_a(s) != 0) ? s : snap[(dst.x + dx) + (dst.y + dy) * DSTRIDE];
            pxl_t got  = dest.data[(dst.x + dx) + (dst.y + dy) * DSTRIDE];
            if (got != want) {
                fprintf(stderr, "BUG: blit pixel (%d,%d): got 0x%08x "
                                "want 0x%08x (seed 0x%08x iter %ld)\n",
                        dst.x + dx, dst.y + dy, got, want, seed, iter);
                abort();
            }
        }
    }
}

/* Verify blit_transformed semantics (scale/flip mapping + alpha) against
 * the pre-op snapshot. Mirrors the gather loop in blit.c. */
static void
check_blit_transformed_semantics(pxl_rect_t pb_r, int x, int y,
                                 int scale, pxl_flip_t flip,
                                 uint32_t seed, long iter) {
    int ox = x + cnv.offset_x;
    int oy = y + cnv.offset_y;

    pxl_rect_t dst = pxl_clip_rect(
        (pxl_rect_t){ox, oy, pb_r.w * scale, pb_r.h * scale}, cnv.scissor);
    if (pxl_rect_is_empty(dst))
        return;

    bool flip_h = (flip & PXL_FLIP_H) != 0;
    bool flip_v = (flip & PXL_FLIP_V) != 0;

    for (int dy = 0; dy < dst.h; dy++) {
        for (int dx = 0; dx < dst.w; dx++) {
            int dst_x = dst.x + dx, dst_y = dst.y + dy;
            int rel_x = dst_x - ox;
            int rel_y = dst_y - oy;
            int sx = flip_h ? pb_r.x + pb_r.w - 1 - rel_x / scale
                            : pb_r.x + rel_x / scale;
            int sy = flip_v ? pb_r.y + pb_r.h - 1 - rel_y / scale
                            : pb_r.y + rel_y / scale;
            pxl_t s = src_px[sx + sy * SW];
            pxl_t want = (pxl_a(s) != 0) ? s : snap[dst_x + dst_y * DSTRIDE];
            pxl_t got  = dest.data[dst_x + dst_y * DSTRIDE];
            if (got != want) {
                fprintf(stderr, "BUG: blit_transformed pixel (%d,%d): got 0x%08x "
                                "want 0x%08x (seed 0x%08x iter %ld)\n",
                        dst_x, dst_y, got, want, seed, iter);
                abort();
            }
        }
    }
}

/* One random source rect guaranteed inside the source buffer. */
static pxl_rect_t
rnd_src_rect(void) {
    pxl_rect_t r;
    r.w = fuzz_rnd_range(0, SW);
    r.h = fuzz_rnd_range(0, SH);
    r.x = fuzz_rnd_range(0, SW - r.w);
    r.y = fuzz_rnd_range(0, SH - r.h);
    return r;
}

static void
run_op(int op, uint32_t seed, long iter) {
    if (getenv("FUZZ_DEBUG"))
        fprintf(stderr, "iter %ld op %d\n", iter, op);
    memcpy(snap, dest.data, sizeof(snap));

    switch (op) {
    case 0: {
        pxl_rect_t r = rnd_src_rect();
        int x = fuzz_rnd_range(-80, DW + 80);
        int y = fuzz_rnd_range(-80, DH + 80);
        pxl_blit_rect(&cnv, &src, r, x, y);
        check_blit_semantics(r, x, y, seed, iter);
        break;
    }
    case 1: {
        pxl_rect_t r = rnd_src_rect();
        int x = fuzz_rnd_range(-80, DW + 80);
        int y = fuzz_rnd_range(-80, DH + 80);
        int scale = fuzz_rnd_range(1, 8);
        pxl_flip_t flip = (pxl_flip_t)(fuzz_rnd() % 4u);
        pxl_blit_transformed(&cnv, &src, r, x, y, scale, flip);
        check_blit_transformed_semantics(r, x, y, scale, flip, seed, iter);
        break;
    }
    case 2:
        pxl_fill_rect(&cnv, fuzz_rnd_range(-80, DW + 80), fuzz_rnd_range(-80, DH + 80),
                      fuzz_rnd_range(1, 200), fuzz_rnd_range(1, 200));
        break;
    case 3:
        pxl_draw_rect(&cnv, fuzz_rnd_range(-80, DW + 80), fuzz_rnd_range(-80, DH + 80),
                      fuzz_rnd_range(1, 200), fuzz_rnd_range(1, 200));
        break;
    case 4: {
        int x0 = fuzz_rnd_range(-200, DW + 200);
        int y0 = fuzz_rnd_range(-200, DH + 200);
        int x1 = fuzz_rnd_range(-200, DW + 200);
        int y1 = fuzz_rnd_range(-200, DH + 200);
        if (getenv("FUZZ_DEBUG"))
            fprintf(stderr, "  draw_line (%d,%d)-(%d,%d) sc=(%d,%d,%d,%d) off=(%d,%d)\n",
                    x0, y0, x1, y1, cnv.scissor.x, cnv.scissor.y, cnv.scissor.w, cnv.scissor.h,
                    cnv.offset_x, cnv.offset_y);
        pxl_draw_line(&cnv, x0, y0, x1, y1);
        break;
    }
    case 5:
        pxl_fill_circle(&cnv, fuzz_rnd_range(-150, DW + 150), fuzz_rnd_range(-150, DH + 150),
                        fuzz_rnd_range(1, 100));
        break;
    case 6: {
        int x = fuzz_rnd_range(-150, DW + 150);
        int y = fuzz_rnd_range(-150, DH + 150);
        int r = fuzz_rnd_range(1, 100);
        if (getenv("FUZZ_DEBUG"))
            fprintf(stderr, "  draw_circle x=%d y=%d r=%d sc=(%d,%d,%d,%d) off=(%d,%d)\n",
                    x, y, r, cnv.scissor.x, cnv.scissor.y, cnv.scissor.w, cnv.scissor.h,
                    cnv.offset_x, cnv.offset_y);
        pxl_draw_circle(&cnv, x, y, r);
        break;
    }
    case 7:
        pxl_fill_triangle(&cnv,
                          fuzz_rnd_range(-300, DW + 300), fuzz_rnd_range(-300, DH + 300),
                          fuzz_rnd_range(-300, DW + 300), fuzz_rnd_range(-300, DH + 300),
                          fuzz_rnd_range(-300, DW + 300), fuzz_rnd_range(-300, DH + 300));
        break;
    default:
        pxl_canvas_clear(&cnv);
        break;
    }

    check_canary(seed, iter, op);
    check_scissor_invariant(seed, iter, op);
}

int
main(int argc, char **argv) {
    uint32_t seed = 0xC0FFEEu;
    long iters = 20000;

    if (argc > 1 && strcmp(argv[1], "stdin") == 0) {
        /* engine mode: up to 4 bytes from stdin seed the PRNG */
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

    fuzz_rng_state = seed ? seed : 1u;

    dest.data   = raw + CANARY;
    dest.width  = DW;
    dest.height = DH;
    dest.stride = DSTRIDE;

    src.data   = src_px;
    src.width  = SW;
    src.height = SH;
    src.stride = SW;

    for (int i = 0; i < SW * SH; i++)
        src_px[i] = fuzz_rnd();   /* random alpha, incl. 0 */

    for (long it = 0; it < iters; it++) {
        for (int i = 0; i < DSTRIDE * DH + 2 * CANARY; i++)
            raw[i] = (i < CANARY || i >= CANARY + DSTRIDE * DH)
                         ? CANARY_PAT : FILL_PAT;

        pxl_canvas_init(&cnv, &dest);
        pxl_canvas_set_scissor(&cnv,
                               fuzz_rnd_range(-20, DW), fuzz_rnd_range(-20, DH),
                               fuzz_rnd_range(0, DW + 40), fuzz_rnd_range(0, DH + 40));
        pxl_canvas_set_offset(&cnv, fuzz_rnd_range(-32, 32), fuzz_rnd_range(-32, 32));
        pxl_canvas_set_color(&cnv, fuzz_rnd());

        run_op(fuzz_rnd_range(0, 8), seed, it);
    }

    printf("fuzz_blit: %ld iterations OK (seed 0x%08x)\n", iters, seed);
    return 0;
}
