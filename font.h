#ifndef PXL_FONT_H
#define PXL_FONT_H

#include <stdint.h>

#include "bitmask.h"

/* Font: bitmask + metadata. Characters stored sequentially by rune.
 * Optional per-glyph arrays enable variable-width fonts (NULL = monospace).
 * Covers a single contiguous rune range [rune_start, rune_end].
 */
typedef struct {
    pxl_bitmask_t  bitmask;         /* Bitmask data (LSB=leftmost) */

    uint32_t       rune_start;      /* First rune in the font */
    uint32_t       rune_end;        /* Last rune in the font (inclusive) */
    uint32_t       fallback_rune;   /* Fallback character (0 = skip) */
    int            tracking;        /* Extra horizontal space (pixels, added to glyph advance) */
    int            leading;         /* Vertical line spacing (pixels, baseline to baseline, excludes glyph_height) */

    int            glyph_height;    /* Glyph height (pixels) */
    const uint8_t *glyph_widths;    /* Per-glyph widths (NULL = use bitmask.width) */
    const uint8_t *glyph_advances;  /* Per-glyph advances (NULL = use glyph_widths or bitmask.width) */
    const int8_t  *glyph_offsets_x; /* Per-glyph X offsets (NULL = 0) */
    const int8_t  *glyph_offsets_y; /* Per-glyph Y offsets (NULL = 0) */
} pxl_font_t;

#endif /* PXL_FONT_H */
