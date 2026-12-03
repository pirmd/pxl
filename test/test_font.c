#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include "buf.h"
#include "canvas.h"
#include "geom.h"
#include "text.h"
#include "text_basic.h"

#define COLOR_WHITE 0xFFFFFFFFU
#define FIXTURE_W 40
#define FIXTURE_H 40

/* Fixture */
static pxl_buf_t g_pb;
static pxl_canvas_t g_cnv;
static pxl_t g_buf_data[FIXTURE_H][FIXTURE_W];

static void
setup_fixture(void) {
    g_pb.width = FIXTURE_W;
    g_pb.height = FIXTURE_H;
    g_pb.stride = FIXTURE_W;
    g_pb.data = &g_buf_data[0][0];
    pxl_canvas_init(&g_cnv, &g_pb);
    memset(g_buf_data, 0, sizeof(g_buf_data));
}

/* Helpers */
static bool
has_pixels_in_rect(pxl_rect_t rect) {
    for (int y = rect.y; y < rect.y + rect.h; y++) {
        for (int x = rect.x; x < rect.x + rect.w; x++) {
            if (g_buf_data[y][x] != 0) return true;
        }
    }
    return false;
}

/* Tests for pxl_font_ascii_8x8 (built-in font exported by text.h) */
static void
test_font_ascii_metrics(void) {
    assert(pxl_font_ascii_8x8.bitmask.width == 8);
    assert(pxl_font_ascii_8x8.glyph_height == 8);
    assert(pxl_font_ascii_8x8.tracking == 1);   /* advance 9 */
    assert(pxl_font_ascii_8x8.leading == 10);    /* line pitch */
    assert(pxl_font_ascii_8x8.rune_start == 0);
    assert(pxl_font_ascii_8x8.rune_end == 127);
}

/* The writer fed with pxl_font_ascii_8x8 must render exactly like the
 * simple text_basic API (both read the same font_8x8.h data). */
static void
test_font_ascii_writer_matches_draw_str(void) {
    static const pxl_font_t *fonts[] = { &pxl_font_ascii_8x8 };
    pxl_writer_t w;
    pxl_writer_init(&w, fonts, 1);

    setup_fixture();
    pxl_canvas_set_color(&g_cnv, COLOR_WHITE);
    pxl_draw_str(&g_cnv, 2, 3, "A\nB");

    static pxl_t expected[FIXTURE_H][FIXTURE_W];
    memcpy(expected, g_buf_data, sizeof expected);

    setup_fixture();
    pxl_canvas_set_color(&g_cnv, COLOR_WHITE);
    pxl_writer_set_cursor(&w, 2, 3);
    pxl_draw_text(&g_cnv, &w, "A\nB");

    assert(memcmp(expected, g_buf_data, sizeof expected) == 0);
}

static void
test_font_ascii_transformed_scale(void) {
    static const pxl_font_t *fonts[] = { &pxl_font_ascii_8x8 };
    pxl_writer_t w;
    pxl_writer_init(&w, fonts, 1);

    setup_fixture();
    pxl_canvas_set_color(&g_cnv, COLOR_WHITE);
    pxl_writer_set_cursor(&w, 2, 2);
    pxl_draw_text_transformed(&g_cnv, &w, "A", 2, PXL_FLIP_NONE);

    pxl_rect_t b1 = pxl_str_bounds("A");
    pxl_rect_t b = pxl_text_bounds_transformed(&w, "A", 2);
    assert(b.w == b1.w * 2 && b.h == b1.h * 2);
    assert(has_pixels_in_rect((pxl_rect_t){2, 2, 16, 16}));
}

int
main(void) {
    test_font_ascii_metrics();
    test_font_ascii_writer_matches_draw_str();
    test_font_ascii_transformed_scale();

    return 0;
}
