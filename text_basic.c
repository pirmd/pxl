#include <assert.h>
#include <stdint.h>

#include "bitmask.h"
#include "blit.h"
#include "canvas.h"
#include "font_8x8.h"
#include "geom.h"

static const pxl_bitmask_t ascii_font = {
    .data = (const uint8_t *)pxl_font_8x8_bitmap,
    .width = PXL_FONT_8X8_GLYPH_W,
    .height = 128 * PXL_FONT_8X8_GLYPH_H,
    .stride = 1,
};

void
pxl_draw_char(pxl_canvas_t *cnv, int x, int y, unsigned char c) {
    assert(cnv && cnv->pb);

    if (c < 32)  c = ' ';
    if (c > 127) c = '?';

    pxl_rect_t char_rect = {0, c * PXL_FONT_8X8_GLYPH_H, PXL_FONT_8X8_GLYPH_W,
                            PXL_FONT_8X8_GLYPH_H};
    pxl_draw_bitmask(cnv, &ascii_font, char_rect, x, y);
}

void
pxl_draw_str(pxl_canvas_t *cnv, int x, int y, const char *str) {
    assert(cnv && cnv->pb);
    assert(str);

    int cur_x = x;
    while (*str) {
        if (*str == '\n') {
            y += PXL_FONT_8X8_ADVANCE_Y;
            cur_x = x;
        } else if (*str == '\t') {
            int tab_stop = 4 * PXL_FONT_8X8_ADVANCE_X;
            int remainder = cur_x % tab_stop;
            cur_x += tab_stop - remainder;
        } else {
            pxl_draw_char(cnv, cur_x, y, (unsigned char)*str);
            cur_x += PXL_FONT_8X8_ADVANCE_X;
        }

        ++str;
    }
}

pxl_rect_t
pxl_char_bounds(unsigned char c) {
    if (c == '\t') {
        return (pxl_rect_t){0, 0, 4 * PXL_FONT_8X8_ADVANCE_X,
                            PXL_FONT_8X8_GLYPH_H};
    }
    return (pxl_rect_t){0, 0, PXL_FONT_8X8_GLYPH_W, PXL_FONT_8X8_GLYPH_H};
}

pxl_rect_t
pxl_str_bounds(const char *str) {
    if (!str || !*str) {
        return (pxl_rect_t){0, 0, 0, 0};  /* Empty string */
    }

    int max_x = 0;
    int cur_x = 0;
    int height = PXL_FONT_8X8_GLYPH_H;  /* Initial height = 1 line */

    while (*str) {
        if (*str == '\n') {
            cur_x = 0;
            height += PXL_FONT_8X8_ADVANCE_Y;
        } else if (*str == '\t') {
            int tab_stop = 4 * PXL_FONT_8X8_ADVANCE_X;
            int remainder = cur_x % tab_stop;
            cur_x += tab_stop - remainder;
        } else {
            cur_x += PXL_FONT_8X8_ADVANCE_X;
        }

        if (cur_x > max_x) max_x = cur_x;
        str++;
    }

    return (pxl_rect_t){0, 0, max_x, height};
}
