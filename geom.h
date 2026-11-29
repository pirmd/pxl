#ifndef PXL_GEOM_H
#define PXL_GEOM_H

#include <assert.h>
#include <limits.h>
#include <stdbool.h>

typedef struct { int x, y, w, h; } pxl_rect_t;
typedef struct { int x, w; } pxl_span_t;

static inline int pxl_min(int a, int b) { return (a < b) ? a : b; }
static inline int pxl_max(int a, int b) { return (a < b) ? b : a; }

/* True if (x, y) is inside r (far edges x + w and y + h exclusive). */
static inline bool
pxl_rect_contains(const pxl_rect_t *r, int x, int y) {
    assert(r);
    assert(r->w >= 0 && r->h >= 0);
    assert(r->x <= INT_MAX - r->w && r->y <= INT_MAX - r->h);

    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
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

    /* Assert to prevent integer overflow in edge calculations */
    assert(in.x <= INT_MAX - in.w);
    assert(bounds.x <= INT_MAX - bounds.w);
    assert(in.y <= INT_MAX - in.h);
    assert(bounds.y <= INT_MAX - bounds.h);

    out.w = pxl_min(in.x + in.w, bounds.x + bounds.w) - out.x;
    out.h = pxl_min(in.y + in.h, bounds.y + bounds.h) - out.y;

    return out;
}

/* Clip span in to bounds; empty result has w <= 0. */
static inline pxl_span_t
pxl_clip_span(pxl_span_t in, pxl_span_t bounds) {
    assert(in.w >= 0);
    assert(bounds.w >= 0);

    pxl_span_t out;

    out.x = pxl_max(in.x, bounds.x);

    /* Assert to prevent integer overflow in edge calculations */
    assert(in.x <= INT_MAX - in.w);
    assert(bounds.x <= INT_MAX - bounds.w);

    out.w = pxl_min(in.x + in.w, bounds.x + bounds.w) - out.x;

    return out;
}

#endif /* PXL_GEOM_H */
