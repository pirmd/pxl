#ifndef PXL_LAYOUT_H
#define PXL_LAYOUT_H

#include <stdint.h>

#include "geom.h"

/* Alignment flags */
typedef enum {
    PXL_ALIGN_LEFT     = (1 << 0),  /* Left alignment */
    PXL_ALIGN_H_CENTER = (1 << 1),  /* Horizontal center */
    PXL_ALIGN_RIGHT    = (1 << 2),  /* Right alignment */

    PXL_ALIGN_TOP      = (1 << 3),  /* Top alignment */
    PXL_ALIGN_V_CENTER = (1 << 4),  /* Vertical center */
    PXL_ALIGN_BOTTOM   = (1 << 5),  /* Bottom alignment */
} pxl_align_t;

/* Align a rectangle within container using PXL_ALIGN_* flags. */
static inline pxl_rect_t
pxl_align_rect(pxl_rect_t r, pxl_rect_t container, pxl_align_t align) {
    /* int64 in the asserts: INT_MAX - w overflows int when w < 0 */
    assert((int64_t)r.x + r.w <= INT_MAX);
    assert((int64_t)container.x + container.w <= INT_MAX);
    assert((int64_t)r.y + r.h <= INT_MAX);
    assert((int64_t)container.y + container.h <= INT_MAX);

    pxl_rect_t out_r = r;

    /* 64-bit intermediates: the asserts above cover x + w, but not the
     * expressions below (container.x + container.w - r.w etc.), which can
     * still overflow int. Compute wide, then assert the result fits. */
    int64_t ox = r.x, oy = r.y;

    if (align & PXL_ALIGN_LEFT) {
        ox = container.x;
    } else if (align & PXL_ALIGN_H_CENTER) {
        ox = (int64_t)container.x + ((int64_t)container.w - r.w) / 2;
    } else if (align & PXL_ALIGN_RIGHT) {
        ox = (int64_t)container.x + container.w - r.w;
    }

    if (align & PXL_ALIGN_TOP) {
        oy = container.y;
    } else if (align & PXL_ALIGN_V_CENTER) {
        oy = (int64_t)container.y + ((int64_t)container.h - r.h) / 2;
    } else if (align & PXL_ALIGN_BOTTOM) {
        oy = (int64_t)container.y + container.h - r.h;
    }

    assert(ox >= INT_MIN && ox <= INT_MAX);
    assert(oy >= INT_MIN && oy <= INT_MAX);
    out_r.x = (int)ox;
    out_r.y = (int)oy;

    return out_r;
}

/* Side flags for rect division */
typedef enum {
    PXL_SIDE_LEFT     = (1 << 0),  /* Left side */
    PXL_SIDE_RIGHT    = (1 << 2),  /* Right side */
    PXL_SIDE_TOP      = (1 << 3),  /* Top side */
    PXL_SIDE_BOTTOM   = (1 << 5),  /* Bottom side */
} pxl_side_t;

/* Split a rectangle either vertically or horizontally. Modifies input rect. */
static inline pxl_rect_t
pxl_split_rect(pxl_rect_t *r, int d, pxl_side_t side) {
    assert(d >= 0);
    assert(r);
    assert((int64_t)r->x + r->w <= INT_MAX);
    assert((int64_t)r->y + r->h <= INT_MAX);

    pxl_rect_t out_r = *r;

    switch (side) {
    case PXL_SIDE_LEFT:
        if (d > r->w) d = r->w;
        out_r.w = d;
        r->x += d;
        r->w -= d;
        break;

    case PXL_SIDE_RIGHT:
        if (d > r->w) d = r->w;
        out_r.x = (r->x + r->w) - d;
        out_r.w = d;
        r->w -= d;
        break;

    case PXL_SIDE_TOP:
        if (d > r->h) d = r->h;
        out_r.h = d;
        r->y += d;
        r->h -= d;
        break;

    case PXL_SIDE_BOTTOM:
        if (d > r->h) d = r->h;
        out_r.y = (r->y + r->h) - d;
        out_r.h = d;
        r->h -= d;
        break;
    }

    return out_r;
}

/* Return a rectangle with padding applied. Positive values shrink, negative
 * grow. */
static inline pxl_rect_t
pxl_pad_rect(pxl_rect_t r, int pad_w, int pad_h) {
    assert((int64_t)r.x + r.w <= INT_MAX);
    assert((int64_t)r.y + r.h <= INT_MAX);
    assert(pad_w <= INT_MAX / 2);
    assert(pad_h <= INT_MAX / 2);

    /* 64-bit intermediates: 2 * pad_w and r.w - 2 * pad_w can overflow
     * int for values the asserts above do not exclude. */
    int64_t out_w = (int64_t)r.w - 2 * (int64_t)pad_w;
    int64_t out_h = (int64_t)r.h - 2 * (int64_t)pad_h;
    int64_t out_x = (out_w > 0) ? (int64_t)r.x + pad_w
                                 : (int64_t)r.x + r.w / 2;
    int64_t out_y = (out_h > 0) ? (int64_t)r.y + pad_h
                                 : (int64_t)r.y + r.h / 2;

    assert(out_x >= INT_MIN && out_x <= INT_MAX);
    assert(out_y >= INT_MIN && out_y <= INT_MAX);
    if (out_w > 0)
        assert(out_w <= INT_MAX);
    if (out_h > 0)
        assert(out_h <= INT_MAX);

    return (pxl_rect_t){
        .x = (int)out_x,
        .y = (int)out_y,
        .w = (out_w > 0) ? (int)out_w : 0,
        .h = (out_h > 0) ? (int)out_h : 0,
    };
}

#endif /* PXL_LAYOUT_H */
