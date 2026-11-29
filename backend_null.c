/* Null backend: in-memory framebuffer, no display. For unit tests and
 * headless environments (VM, CI, ssh without X11). All window flags are
 * accepted and ignored. There is no screen to query: FULLSCREEN honors the
 * requested size and defaults to 640x480 when w/h are 0.
 * Input is always empty; wait_events sleeps one frame (~16 ms) so
 * pxl_app_advance_wait() does not busy-loop. */

/* nanosleep/clock_gettime are POSIX.1-2008, hidden by glibc under strict
 * -std=c99 without a feature-test macro. Must precede all includes. */
#define _POSIX_C_SOURCE 200809L

#include "backend.h"
#include "buf.h"
#include "err.h"
#include "input.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

/* FULLSCREEN default size when w/h are 0 (no screen to query) */
#define NULL_FULLSCREEN_W 640
#define NULL_FULLSCREEN_H 480
#define NULL_FRAME_MS     16

static struct {
    pxl_t          *data;
    int             width;
    int             height;
    int             stride;
    int             fullscreen;
    struct timespec t0;
} g_null;

pxl_err_t
pxl_backend_init(const char *title, int w, int h, pxl_backend_flags_t flags) {
    pxl_backend_deinit();

    if (!title)
        return PXL_E_INVALID_PARAM;

    if (flags & PXL_BACKEND_FULLSCREEN) {
        if (w <= 0) w = NULL_FULLSCREEN_W;
        if (h <= 0) h = NULL_FULLSCREEN_H;
    } else if (w <= 0 || h <= 0) {
        return PXL_E_INVALID_PARAM;
    }

    g_null.stride = pxl_calc_stride(w);
    if ((uint64_t)g_null.stride * (uint64_t)h > SIZE_MAX / sizeof(pxl_t))
        return PXL_E_INVALID_PARAM;

    g_null.data = malloc((size_t)g_null.stride * (size_t)h * sizeof(pxl_t));
    if (!g_null.data) {
        pxl_log("null backend: framebuffer allocation failed");
        return PXL_E_OUT_OF_MEM;
    }

    g_null.width = w;
    g_null.height = h;
    g_null.fullscreen = (flags & PXL_BACKEND_FULLSCREEN) ? 1 : 0;
    clock_gettime(CLOCK_MONOTONIC, &g_null.t0);

    return PXL_SUCCESS;
}

void
pxl_backend_deinit(void) {
    free(g_null.data);
    g_null.data = NULL;
    g_null.width = 0;
    g_null.height = 0;
    g_null.stride = 0;
    g_null.fullscreen = 0;
}

pxl_err_t
pxl_backend_begin_frame(pxl_buf_t *out_pb) {
    assert(out_pb);
    assert(g_null.data && g_null.width > 0 && g_null.height > 0);

    out_pb->data = g_null.data;
    out_pb->width = g_null.width;
    out_pb->height = g_null.height;
    out_pb->stride = g_null.stride;

    return PXL_SUCCESS;
}

pxl_err_t
pxl_backend_end_frame(void) {
    assert(g_null.data);
    return PXL_SUCCESS;  /* frame stays in memory, nothing to present */
}

double
pxl_backend_get_time(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - g_null.t0.tv_sec)
         + (double)(now.tv_nsec - g_null.t0.tv_nsec) / 1e9;
}

void
pxl_backend_get_window_size(int *out_w, int *out_h) {
    assert(out_w && out_h);
    *out_w = g_null.width;
    *out_h = g_null.height;
}

pxl_err_t
pxl_backend_toggle_fullscreen(void) {
    assert(g_null.data);
    g_null.fullscreen ^= 1;
    return PXL_SUCCESS;  /* no screen: size unchanged */
}

void
pxl_backend_poll_events(pxl_input_t *in) {
    assert(in);
    /* no event source: input state unchanged */
}

void
pxl_backend_wait_events(pxl_input_t *in) {
    assert(in);
    /* Emulate a frame pace instead of busy-looping */
    struct timespec ts = { NULL_FRAME_MS / 1000,
                           (long)(NULL_FRAME_MS % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

bool
pxl_backend_has_typed_text(void) {
    return false;
}

int
pxl_backend_get_typed_text(char *out_text, int out_text_max_len) {
    assert(out_text);
    assert(out_text_max_len > 0);
    out_text[0] = '\0';
    return 0;
}
