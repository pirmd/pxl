#include <assert.h>
#include <stdbool.h>
#include <stddef.h>  /* for NULL */
#include <stdint.h>  /* for uint8_t */

#include "blit.h"
#include "font_8x8.h"
#include "geom.h"
#include "text.h"

/* The built-in 8x8 font as a pxl_font_t (raw bitmap in font_8x8.h). */
#define ASCII_8X8_NRUNES (PXL_FONT_8X8_RUNE_LAST - PXL_FONT_8X8_RUNE_FIRST + 1)

const pxl_font_t pxl_font_ascii_8x8 = {
    .bitmask = {.data = (const uint8_t *)pxl_font_8x8_bitmap,
                .width = PXL_FONT_8X8_GLYPH_W,
                .height = ASCII_8X8_NRUNES * PXL_FONT_8X8_GLYPH_H,
                .stride = (PXL_FONT_8X8_GLYPH_W + 7) / 8},
    .rune_start = PXL_FONT_8X8_RUNE_FIRST,
    .rune_end = PXL_FONT_8X8_RUNE_LAST,
    .fallback_rune = '?',
    .tracking = PXL_FONT_8X8_ADVANCE_X - PXL_FONT_8X8_GLYPH_W,
    .leading = PXL_FONT_8X8_ADVANCE_Y,
    .glyph_height = PXL_FONT_8X8_GLYPH_H,
    .glyph_widths = NULL,
    .glyph_advances = NULL,
    .glyph_offsets_x = NULL,
    .glyph_offsets_y = NULL,
};

/* Tab stop advance in pixels. */
static int
writer_tab_advance(const pxl_writer_t *w) {
    assert(w && w->font_count > 0);
    return w->tab_width * (w->fonts[0]->bitmask.width + w->tracking);
}

/* Writer helper: find a rune in the writer's font list.
 * Tries each font in order. If found, returns the font, actual rune (after
 * fallback), and glyph index.
 * If not found even with fallback, returns false.
 */
static bool
writer_find_glyph(const pxl_writer_t *w, uint32_t rune,
                  const pxl_font_t **out_font, int *out_idx) {
    assert(w && w->font_count > 0);

    /* First, try to find the rune in any font */
    for (size_t i = 0; i < w->font_count; i++) {
        const pxl_font_t *font = w->fonts[i];

        if (rune >= font->rune_start && rune <= font->rune_end) {
            *out_font = font;
            *out_idx = (int)(rune - font->rune_start);
            assert(*out_idx >= 0 && *out_idx <= (int)(font->rune_end - font->rune_start));
            return true;
        }
    }

    /* If not found, try fallbacks in order */
    for (size_t i = 0; i < w->font_count; i++) {
        const pxl_font_t *font = w->fonts[i];

        if (font->fallback_rune != 0 &&
            font->fallback_rune >= font->rune_start &&
            font->fallback_rune <= font->rune_end) {
            *out_font = font;
            *out_idx = (int)(font->fallback_rune - font->rune_start);
            return true;
        }
    }

    return false;
}

/* Font helper: get glyph metrics for a given index.
 * If per-glyph arrays are NULL, uses bitmask.width for width and 0 for offsets.
 */
static void
font_glyph_metrics(const pxl_font_t *font, int idx,
                   int *w, int *h, int *advance,
                    int *offset_x, int *offset_y) {
    int glyph_w = (font->glyph_widths) ? font->glyph_widths[idx] : font->bitmask.width;
    if (w) *w = glyph_w;
    if (h) *h = font->glyph_height;
    if (advance) *advance = (font->glyph_advances) ? font->glyph_advances[idx] : glyph_w;
    if (offset_x) *offset_x = (font->glyph_offsets_x) ? font->glyph_offsets_x[idx] : 0;
    if (offset_y) *offset_y = (font->glyph_offsets_y) ? font->glyph_offsets_y[idx] : 0;
}

int
pxl_utf8_decode(const char *text, uint32_t *out_codepoint) {
    assert(text && out_codepoint);

    unsigned char c0 = (unsigned char)text[0];
    uint32_t cp;
    int len;

    /* ASCII (1 byte) */
    if (c0 < 0x80) {
        *out_codepoint = c0;
        return 1;
    }

    /* Continuation byte as first byte -> invalid */
    if ((c0 & 0xC0) == 0x80)
        goto invalid;

    /* Determine sequence length and extract leading bits */
    if (c0 < 0xE0) { len = 2; cp = c0 & 0x1F; }
    else if (c0 < 0xF0) { len = 3; cp = c0 & 0x0F; }
    else if (c0 < 0xF8) { len = 4; cp = c0 & 0x07; }
    else goto invalid;

    /* Validate continuation bytes and decode */
    for (int i = 1; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\0' || (c & 0xC0) != 0x80)
            goto invalid;
        cp = (cp << 6) | (c & 0x3F);
    }

    /* Validate codepoint ranges */
    if ((len == 2 && cp < 0x80) ||
        (len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) ||
        (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)))
        goto invalid;

    *out_codepoint = cp;
    return len;

invalid:
    *out_codepoint = 0xFFFD;
    return 1;
}

void
pxl_writer_init(pxl_writer_t *w, const pxl_font_t **fonts, size_t font_count) {
    assert(w);
    assert(fonts && font_count > 0);
    for (size_t i = 0; i < font_count; i++) {
        assert(fonts[i] && fonts[i]->bitmask.data && fonts[i]->bitmask.width > 0 &&
               fonts[i]->rune_start <= fonts[i]->rune_end && fonts[i]->glyph_height > 0);
    }

    w->fonts     = fonts;
    w->font_count = font_count;
    w->tracking  = fonts[0]->tracking;
    w->leading   = fonts[0]->leading;
    w->tab_width = 4;

    pxl_writer_set_cursor(w, 0, 0);
}

void
pxl_draw_rune(pxl_canvas_t *cnv, pxl_writer_t *w, uint32_t rune) {
    assert(cnv && w && w->font_count > 0);

    switch (rune) {
    case '\n':
        w->x = w->line_start_x;
        w->y += w->leading;
        return;

    case '\r':
        w->x = w->line_start_x;
        return;

    case '\t':
        w->x += writer_tab_advance(w);
        return;
    }

    const pxl_font_t *font;
    int idx;
    if (!writer_find_glyph(w, rune, &font, &idx)) {
        /* Rune not found and no fallback available: advance cursor with default
         * metrics */
        w->x += w->fonts[0]->bitmask.width + w->tracking;
        return;
    }

    int glyph_w, glyph_h, advance, offset_x, offset_y;
    font_glyph_metrics(font, idx, &glyph_w, &glyph_h, &advance, &offset_x, &offset_y);

    assert((idx + 1) * glyph_h <= font->bitmask.height);
    assert(glyph_w <= font->bitmask.width);

    pxl_draw_bitmask(cnv, &font->bitmask,
        (pxl_rect_t){.y = idx * font->glyph_height, .w = glyph_w, .h = glyph_h},
        w->x + offset_x, w->y + offset_y);

    w->x += advance + w->tracking;
}

void
pxl_draw_text(pxl_canvas_t *cnv, pxl_writer_t *w, const char *txt) {
    assert(cnv && w);
    assert(txt);

    uint32_t codepoint;
    while (*txt) {
        txt += pxl_utf8_decode(txt, &codepoint);
        pxl_draw_rune(cnv, w, codepoint);
    }
}

pxl_rect_t
pxl_text_bounds(const pxl_writer_t *w, const char *txt) {
    assert(w && w->font_count > 0);
    assert(txt);

    const int tracking = w->tracking;
    const int leading = w->leading ? w->leading : w->fonts[0]->leading;
    const int glyph_height = w->fonts[0]->glyph_height;

    pxl_rect_t b = {0};
    int width = 0;
    int newline_count = 0;

    uint32_t codepoint;
    while (*txt) {
        txt += pxl_utf8_decode(txt, &codepoint);
        uint32_t rune = codepoint;

        switch (rune) {
            case '\n':
                if (width > b.w) b.w = width;
                width = 0;
                newline_count++;
                continue;

            case '\r':
                if (width > b.w) b.w = width;
                width = 0;
                continue;

            case '\t':
                width += writer_tab_advance(w);
                continue;
        }

        const pxl_font_t *font;
        int idx;
        if (!writer_find_glyph(w, rune, &font, &idx)) {
            /* Rune not found: add default advance to width */
            width += w->fonts[0]->bitmask.width + tracking;
            continue;
        }

        int glyph_w, advance;
        font_glyph_metrics(font, idx, &glyph_w, NULL, &advance, NULL, NULL);

        width += advance + tracking;
    }

    if (width > b.w) b.w = width;

    /* Calculate height: y advances by `leading` per \n (leading is the
     * full baseline-to-baseline distance already, see pxl_draw_rune).
     * So the box only needs one glyph_height, for the last line's own
     * row; each \n before it only adds leading. */
    bool has_content = (newline_count > 0 || width > 0);
    b.h = has_content ? (glyph_height + newline_count * leading) : 0;

    return b;
}

pxl_rect_t
pxl_rune_bounds(const pxl_writer_t *w, uint32_t rune) {
    assert(w && w->font_count > 0);

    /* Control characters return zero bounds */
    switch (rune) {
        case '\n':
        case '\r':
        case '\t':
            return (pxl_rect_t){0};
    }

    const pxl_font_t *font;
    int idx;
    if (!writer_find_glyph(w, rune, &font, &idx)) {
        /* Rune not found: return default bounds from first font */
        return (pxl_rect_t){0, 0, w->fonts[0]->bitmask.width, w->fonts[0]->glyph_height};
    }

    int glyph_w, glyph_h;
    font_glyph_metrics(font, idx, &glyph_w, &glyph_h, NULL, NULL, NULL);

    return (pxl_rect_t){0, 0, glyph_w, glyph_h};
}


pxl_rect_t
pxl_text_bounds_n(const pxl_writer_t *w, const char *txt, size_t max_bytes) {
    assert(w && w->font_count > 0);
    assert(txt);

    const int tracking = w->tracking;
    const int leading = w->leading ? w->leading : w->fonts[0]->leading;
    const int glyph_height = w->fonts[0]->glyph_height;

    pxl_rect_t b = {0};
    int width = 0;
    int newline_count = 0;
    size_t bytes_consumed = 0;

    uint32_t codepoint;
    while (*txt && bytes_consumed < max_bytes) {
        size_t byte_len = (size_t)pxl_utf8_decode(txt, &codepoint);
        if (bytes_consumed + byte_len > max_bytes) {
            break; /* Stop before partial rune */
        }
        txt += (int)byte_len;
        bytes_consumed += byte_len;

        uint32_t rune = codepoint;

        switch (rune) {
            case '\n':
                if (width > b.w) b.w = width;
                width = 0;
                newline_count++;
                continue;

            case '\r':
                if (width > b.w) b.w = width;
                width = 0;
                continue;

            case '\t':
                width += writer_tab_advance(w);
                continue;
        }

        const pxl_font_t *font;
        int idx;
        if (!writer_find_glyph(w, rune, &font, &idx)) {
            width += w->fonts[0]->bitmask.width + tracking;
            continue;
        }

        int glyph_w, advance;
        font_glyph_metrics(font, idx, &glyph_w, NULL, &advance, NULL, NULL);

        width += advance + tracking;
    }

    if (width > b.w) b.w = width;

    /* Calculate height: see pxl_text_bounds for why glyph_height is
     * counted once (last line) plus newline_count * leading. */
    bool has_content = (newline_count > 0 || width > 0);
    b.h = has_content ? (glyph_height + newline_count * leading) : 0;

    return b;
}

void
pxl_draw_text_n(pxl_canvas_t *cnv, pxl_writer_t *w, const char *txt, size_t max_bytes) {
    assert(cnv && w && w->font_count > 0);
    assert(txt);

    size_t bytes_consumed = 0;
    uint32_t codepoint;

    while (*txt && bytes_consumed < max_bytes) {
        size_t byte_len = (size_t)pxl_utf8_decode(txt, &codepoint);
        if (bytes_consumed + byte_len > max_bytes) {
            break; /* Stop before partial rune */
        }
        txt += (int)byte_len;
        bytes_consumed += byte_len;

        pxl_draw_rune(cnv, w, codepoint);
    }
}

pxl_rect_t
pxl_textline_bounds(const pxl_writer_t *w, const char *txt) {
    assert(w && w->font_count > 0);
    assert(txt);

    const int tracking = w->tracking;
    const int glyph_height = w->fonts[0]->glyph_height;

    pxl_rect_t b = {0};
    int width = 0;

    if (!*txt) {
        /* Empty string */
        return (pxl_rect_t){0};
    }

    uint32_t codepoint;
    while (*txt) {
        size_t byte_len = (size_t)pxl_utf8_decode(txt, &codepoint);

        if (codepoint == '\n') {
            if (width > b.w) b.w = width;
            b.h = glyph_height;
            return b;
        }

        if (codepoint == '\r') {
            /* Check for \r\n */
            if (txt[byte_len] == '\n') {
                if (width > b.w) b.w = width;
                b.h = glyph_height;
                return b;
            }
            /* Single \r */
            if (width > b.w) b.w = width;
            b.h = glyph_height;
            return b;
        }

        txt += (int)byte_len;

        if (codepoint == '\t') {
            width += writer_tab_advance(w);
            continue;
        }

        const pxl_font_t *font;
        int idx;
        if (!writer_find_glyph(w, codepoint, &font, &idx)) {
            width += w->fonts[0]->bitmask.width + tracking;
            continue;
        }

        int advance;
        font_glyph_metrics(font, idx, NULL, NULL, &advance, NULL, NULL);

        width += advance + tracking;
    }

    if (width > b.w) b.w = width;
    b.h = glyph_height;

    return b;
}

void
pxl_draw_textline(pxl_canvas_t *cnv, pxl_writer_t *w, const char *txt) {
    assert(cnv && w && w->font_count > 0);
    assert(txt);

    const int leading = w->leading ? w->leading : w->fonts[0]->leading;
    uint32_t codepoint;

    while (*txt) {
        size_t byte_len = (size_t)pxl_utf8_decode(txt, &codepoint);
        txt += (int)byte_len;

        if (codepoint == '\n') {
            w->x = w->line_start_x;
            w->y += leading;
            return;
        }

        if (codepoint == '\r') {
            w->x = w->line_start_x;
            /* Check for \r\n: treat as \n */
            if (*txt == '\n') {
                w->y += leading;
            }
            return;
        }

        pxl_draw_rune(cnv, w, codepoint);
    }
}

pxl_rect_t
pxl_rune_bounds_transformed(const pxl_writer_t *w, uint32_t rune, int scale) {
    assert(w);
    assert(scale >= 1);

    pxl_rect_t bounds = pxl_rune_bounds(w, rune);
    return (pxl_rect_t){0, 0, bounds.w * scale, bounds.h * scale};
}

pxl_rect_t
pxl_text_bounds_transformed(const pxl_writer_t *w, const char *txt, int scale) {
    assert(w);
    assert(scale >= 1);
    assert(txt);

    pxl_rect_t bounds = pxl_text_bounds(w, txt);
    return (pxl_rect_t){0, 0, bounds.w * scale, bounds.h * scale};
}

/* Draw a rune with scaling and flipping. scale must be >= 1.
 * If flip contains PXL_FLIP_H, cursor moves left after drawing; if
 * PXL_FLIP_V, cursor moves up.
 * \n respects flip: in PXL_FLIP_H mode, X position is preserved as start of
 * next line.
 */
void
pxl_draw_rune_transformed(pxl_canvas_t *cnv, pxl_writer_t *w, uint32_t rune, int scale, pxl_flip_t flip) {
    assert(cnv && w);
    assert(scale >= 1);

    int dx = (flip & PXL_FLIP_H) ? -1 : 1;
    int dy = (flip & PXL_FLIP_V) ? -1 : 1;
    int leading = (w->leading ? w->leading : w->fonts[0]->leading) * scale;

    switch (rune) {
    case '\n':
        if (flip & PXL_FLIP_H) {
            /* In horizontal flip mode: current X becomes start of next line.
             * This allows right-to-left text to continue from the right
             * edge. */
            w->line_start_x = w->x;
        } else {
            w->x = w->line_start_x;
        }
        w->y += dy * leading;
        return;

    case '\r':
        w->x = w->line_start_x;
        /* Note: \r with flip modes assumes line_start_x was set correctly
         * (e.g., by pxl_draw_text_transformed). For direct
         * pxl_draw_rune_transformed calls, user must initialize writer
         * accordingly. */
        return;

    case '\t':
        w->x += dx * writer_tab_advance(w) * scale;
        return;
    }

    const pxl_font_t *font;
    int idx;
    if (!writer_find_glyph(w, rune, &font, &idx)) {
        /* Rune not found and no fallback available: advance cursor with default
         * metrics */
        w->x += dx * (w->fonts[0]->bitmask.width + w->tracking) * scale;
        return;
    }

    int glyph_w, glyph_h, advance, offset_x, offset_y;
    font_glyph_metrics(font, idx, &glyph_w, &glyph_h, &advance, &offset_x, &offset_y);

    assert((idx + 1) * glyph_h <= font->bitmask.height);
    assert(glyph_w <= font->bitmask.width);

    pxl_draw_bitmask_transformed(cnv, &font->bitmask,
        (pxl_rect_t){.y = idx * font->glyph_height, .w = glyph_w, .h = glyph_h},
        w->x + offset_x, w->y + offset_y,
        scale, flip);

    w->x += dx * (advance + w->tracking) * scale;
}

/* Draw text with scaling and flipping. scale must be >= 1.
 * Sets starting position based on flip: right-to-left for PXL_FLIP_H,
 * bottom-to-top for PXL_FLIP_V.
 */
void
pxl_draw_text_transformed(pxl_canvas_t *cnv, pxl_writer_t *w, const char *txt, int scale, pxl_flip_t flip) {
    assert(cnv && w);
    assert(scale >= 1);
    assert(txt);

    pxl_rect_t bounds = pxl_text_bounds_transformed(w, txt, scale);
    w->x += (flip & PXL_FLIP_H) ? bounds.w : 0;
    w->y += (flip & PXL_FLIP_V) ? bounds.h : 0;
    w->line_start_x = w->x;

    uint32_t codepoint;
    while (*txt) {
        txt += pxl_utf8_decode(txt, &codepoint);
        pxl_draw_rune_transformed(cnv, w, codepoint, scale, flip);
    }

}
