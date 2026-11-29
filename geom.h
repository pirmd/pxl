#ifndef PXL_GEOM_H
#define PXL_GEOM_H

#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct { int x, y, w, h; } pxl_rect_t;
typedef struct { int x, w; } pxl_span_t;

static inline int pxl_min(int a, int b) { return (a < b) ? a : b; }
static inline int pxl_max(int a, int b) { return (a < b) ? b : a; }

/* True if (x, y) is inside r (far edges x + w and y + h exclusive). */
static inline bool
pxl_rect_contains(const pxl_rect_t *r, int x, int y) {
    assert(r);
    assert(r->w >= 0 && r->h >= 0);
    /* int64 edges: bounds x + w / y + h from above only, as before, but
     * the comparison below must not overflow int either */
    int64_t xw = (int64_t)r->x + r->w, yh = (int64_t)r->y + r->h;
    assert(xw <= INT_MAX && yh <= INT_MAX);

    return x >= r->x && x < xw && y >= r->y && y < yh;
}

/* True if r covers no pixel (w or h <= 0). */
static inline bool
pxl_rect_is_empty(pxl_rect_t r) {
    return r.w <= 0 || r.h <= 0;
}

/* Clip rect in to bounds; check the result with pxl_rect_is_empty. */
static inline pxl_rect_t
pxl_clip_rect(pxl_rect_t in, pxl_rect_t bounds) {
    assert(in.w >= 0 && in.h >= 0);
    assert(bounds.w >= 0 && bounds.h >= 0);

    pxl_rect_t out;

    out.x = pxl_max(in.x, bounds.x);
    out.y = pxl_max(in.y, bounds.y);

    /* 64-bit edges and difference: int could underflow below INT_MIN
     * (the old asserts only bounded x + w from above) or overflow in the
     * final subtraction. Compute wide, then assert the results fit. */
    int64_t in_xw = (int64_t)in.x + in.w,         in_yh = (int64_t)in.y + in.h;
    int64_t b_xw  = (int64_t)bounds.x + bounds.w, b_yh  = (int64_t)bounds.y + bounds.h;
    assert(in_xw >= INT_MIN && in_xw <= INT_MAX);
    assert(b_xw  >= INT_MIN && b_xw  <= INT_MAX);
    assert(in_yh >= INT_MIN && in_yh <= INT_MAX);
    assert(b_yh  >= INT_MIN && b_yh  <= INT_MAX);

    int64_t w = (in_xw < b_xw ? in_xw : b_xw) - out.x;
    int64_t h = (in_yh < b_yh ? in_yh : b_yh) - out.y;
    assert(w >= INT_MIN && w <= INT_MAX);
    assert(h >= INT_MIN && h <= INT_MAX);

    out.w = (int)w;
    out.h = (int)h;

    return out;
}

/* Clip span in to bounds; empty result has w <= 0. */
static inline pxl_span_t
pxl_clip_span(pxl_span_t in, pxl_span_t bounds) {
    assert(in.w >= 0);
    assert(bounds.w >= 0);

    pxl_span_t out;

    out.x = pxl_max(in.x, bounds.x);

    /* 64-bit edge and difference, same as pxl_clip_rect */
    int64_t in_xw = (int64_t)in.x + in.w;
    int64_t b_xw  = (int64_t)bounds.x + bounds.w;
    assert(in_xw >= INT_MIN && in_xw <= INT_MAX);
    assert(b_xw  >= INT_MIN && b_xw  <= INT_MAX);

    int64_t w = (in_xw < b_xw ? in_xw : b_xw) - out.x;
    assert(w >= INT_MIN && w <= INT_MAX);

    out.w = (int)w;

    return out;
}

#endif /* PXL_GEOM_H */
