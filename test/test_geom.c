#include <assert.h>
#include <limits.h>
#include "geom.h"

static void
test_min_max(void) {
    assert(pxl_min(10, 20) == 10);
    assert(pxl_min(20, 10) == 10);
    assert(pxl_min(-5, 0) == -5);

    assert(pxl_max(10, 20) == 20);
    assert(pxl_max(20, 10) == 20);
    assert(pxl_max(-5, 0) == 0);
}

static void
test_rect_contains(void) {
    pxl_rect_t r = {2, 3, 4, 5};
    assert(pxl_rect_contains(&r, 2, 3));   /* top-left corner is inside */
    assert(pxl_rect_contains(&r, 5, 7));   /* last point inside */
    assert(!pxl_rect_contains(&r, 6, 3));  /* x + w exclusive */
    assert(!pxl_rect_contains(&r, 2, 8));  /* y + h exclusive */
    assert(!pxl_rect_contains(&r, 1, 3));
    assert(!pxl_rect_contains(&r, 2, 2));
    assert(!pxl_rect_contains(&r, -2, -3));
}

static void
test_rect_contains_negative_origin(void) {
    pxl_rect_t r = {-10, -10, 5, 5};
    assert(pxl_rect_contains(&r, -10, -10));
    assert(pxl_rect_contains(&r, -6, -6));
    assert(!pxl_rect_contains(&r, -5, -10));  /* x + w exclusive */
    assert(!pxl_rect_contains(&r, -11, -10));
}

static void
test_rect_contains_empty(void) {
    pxl_rect_t r = {0, 0, 0, 5};
    assert(!pxl_rect_contains(&r, 0, 0));
}

static void
test_rect_is_empty(void) {
    assert(pxl_rect_is_empty((pxl_rect_t){0, 0, 0, 5}));
    assert(pxl_rect_is_empty((pxl_rect_t){0, 0, 5, 0}));
    assert(pxl_rect_is_empty((pxl_rect_t){0, 0, -1, 5}));
    assert(!pxl_rect_is_empty((pxl_rect_t){0, 0, 1, 1}));
}

static void
test_clip_span_fully_outside(void) {
    pxl_span_t out;

    out = pxl_clip_span((pxl_span_t){-10, 5}, (pxl_span_t){0, 100});
    assert(out.w <= 0);
    out = pxl_clip_span((pxl_span_t){110, 5}, (pxl_span_t){0, 100});
    assert(out.w <= 0);
}

static void
test_clip_span_fully_inside(void) {
    pxl_span_t out = pxl_clip_span((pxl_span_t){10, 20}, (pxl_span_t){0, 100});
    assert(out.x == 10 && out.w == 20);
}

static void
test_clip_span_partial(void) {
    pxl_span_t out;

    out = pxl_clip_span((pxl_span_t){-5, 20}, (pxl_span_t){0, 100});
    assert(out.x == 0 && out.w == 15);

    out = pxl_clip_span((pxl_span_t){90, 20}, (pxl_span_t){0, 100});
    assert(out.x == 90 && out.w == 10);
}

static void
test_clip_span_edge_cases(void) {
    pxl_span_t out;

    out = pxl_clip_span((pxl_span_t){10, 0}, (pxl_span_t){0, 100});
    assert(out.w <= 0);

    out = pxl_clip_span((pxl_span_t){-10, 120}, (pxl_span_t){0, 100});
    assert(out.x == 0 && out.w == 100);
}

static void
test_clip_rect_fully_inside(void) {
    pxl_rect_t r = {10, 10, 20, 20};
    pxl_rect_t out = pxl_clip_rect(r, (pxl_rect_t){0, 0, 100, 100});
    assert(!pxl_rect_is_empty(out));
    assert(out.x == 10 && out.y == 10 && out.w == 20 && out.h == 20);
}

static void
test_clip_rect_fully_outside(void) {
    pxl_rect_t r = {110, 110, 20, 20};
    assert(pxl_rect_is_empty(pxl_clip_rect(r, (pxl_rect_t){0, 0, 100, 100})));
}

static void
test_clip_rect_partial(void) {
    pxl_rect_t r = {-10, -10, 40, 40};
    pxl_rect_t out = pxl_clip_rect(r, (pxl_rect_t){0, 0, 100, 100});
    assert(!pxl_rect_is_empty(out));
    assert(out.x == 0 && out.y == 0 && out.w == 30 && out.h == 30);
}

static void
test_int_boundaries(void) {
    /* edge lands exactly on INT_MIN: result w = INT_MIN, must not wrap */
    pxl_rect_t out = pxl_clip_rect((pxl_rect_t){INT_MIN, 0, 0, 5},
                                   (pxl_rect_t){0, 0, 100, 100});
    assert(out.x == 0 && out.w == INT_MIN);

    /* span edge exactly on INT_MIN */
    pxl_span_t s = pxl_clip_span((pxl_span_t){INT_MIN, 0}, (pxl_span_t){0, 100});
    assert(s.x == 0 && s.w == INT_MIN);

    /* contains with INT_MIN origin */
    pxl_rect_t r = {INT_MIN, 0, 5, 5};
    assert(pxl_rect_contains(&r, INT_MIN + 4, 0));
    assert(!pxl_rect_contains(&r, INT_MIN + 5, 0));
}

int
main(void) {
    test_min_max();

    test_rect_contains();
    test_rect_contains_negative_origin();
    test_rect_contains_empty();
    test_rect_is_empty();

    test_clip_span_fully_outside();
    test_clip_span_fully_inside();
    test_clip_span_partial();
    test_clip_span_edge_cases();

    test_clip_rect_fully_inside();
    test_clip_rect_fully_outside();
    test_clip_rect_partial();

    test_int_boundaries();

    return 0;
}
