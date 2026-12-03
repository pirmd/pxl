#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "backend.h"
#include "text.h"

static void
log_to_stderr(const char *msg) {
    fprintf(stderr, "%s\n", msg);
}

/* Skip (return false) when no display server is available: an environment
 * limitation (e.g. a fresh Xvfb under xvfb-run not yet accepting
 * connections), not a library bug. */
static bool
init_or_skip(int w, int h, pxl_backend_flags_t flags) {
    pxl_err_t e = pxl_backend_init("test", w, h, flags);
    if (e == PXL_E_NO_DISPLAY) {
        fprintf(stderr, "Warning: no display available, test skipped\n");
        return false;
    }
    assert(e == PXL_SUCCESS);
    return true;
}

static void
test_pxl_backend_init_invalid_params(void) {
    /* Title cannot be NULL */
    assert(pxl_backend_init(NULL, 100, 100, PXL_BACKEND_HIDDEN) == PXL_E_INVALID_PARAM);

    /* Width must be positive (unless in fullscreen mode) */
    assert(pxl_backend_init("test", 0, 100, PXL_BACKEND_HIDDEN) == PXL_E_INVALID_PARAM);
    assert(pxl_backend_init("test", -1, 100, PXL_BACKEND_HIDDEN) == PXL_E_INVALID_PARAM);

    /* Height must be positive (unless in fullscreen mode) */
    assert(pxl_backend_init("test", 100, 0, PXL_BACKEND_HIDDEN) == PXL_E_INVALID_PARAM);
    assert(pxl_backend_init("test", 100, -1, PXL_BACKEND_HIDDEN) == PXL_E_INVALID_PARAM);

    /* deinit must be safe even after a failed init */
    pxl_backend_deinit();
}

static void
test_pxl_backend_init_fullscreen_zero_size(void) {
    int w, h;

    /* In fullscreen mode, width/height can be 0 to use screen resolution */
    if (!init_or_skip(0, 0, PXL_BACKEND_FULLSCREEN | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w > 0 && h > 0);
    pxl_backend_deinit();

    /* Also works with only width = 0 */
    if (!init_or_skip(0, 1080, PXL_BACKEND_FULLSCREEN | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w > 0 && h > 0);
    pxl_backend_deinit();

    /* And only height = 0 */
    if (!init_or_skip(1920, 0, PXL_BACKEND_FULLSCREEN | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w > 0 && h > 0);
    pxl_backend_deinit();
}

static void
test_pxl_backend_deinit_safety(void) {
    int w, h;

    /* Deinit without prior init should not crash */
    pxl_backend_deinit();

    /* Double deinit should not crash, and the backend can be re-initialized */
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;
    pxl_backend_deinit();
    pxl_backend_deinit();
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w == 100 && h == 100);
    pxl_backend_deinit();
}

static void
test_pxl_backend_flags(void) {
    int w, h;

    /* Hidden flag should work (avoids display artifacts) */
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w == 100 && h == 100);
    pxl_backend_deinit();

    /* Fullscreen flag should work (even if not visible due to HIDDEN) */
    if (!init_or_skip(100, 100, PXL_BACKEND_FULLSCREEN | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w > 0 && h > 0);
    pxl_backend_deinit();

    /* Centered flag should work */
    if (!init_or_skip(100, 100, PXL_BACKEND_CENTERED | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w == 100 && h == 100);
    pxl_backend_deinit();

    /* VSYNC flag should work (may be ignored by some backends) */
    if (!init_or_skip(100, 100, PXL_BACKEND_VSYNC | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_deinit();

    /* Combined flags should work */
    if (!init_or_skip(100, 100, PXL_BACKEND_CENTERED | PXL_BACKEND_VSYNC | PXL_BACKEND_HIDDEN)) return;
    pxl_backend_get_window_size(&w, &h);
    assert(w == 100 && h == 100);
    pxl_backend_deinit();
}

static void
test_pxl_backend_get_window_size_basic(void) {
    int w = 128, h = 64;
    if (!init_or_skip(w, h, PXL_BACKEND_HIDDEN)) return;

    int out_w, out_h;
    pxl_backend_get_window_size(&out_w, &out_h);
    assert(out_w == w);
    assert(out_h == h);

    pxl_backend_deinit();
}

static void
test_pxl_backend_large_buffer(void) {
    /* Test that backend handles very large dimensions (beyond typical XShm
     * limits). This verifies the fallback to heap-allocated buffer works
     * correctly. */
    if (!init_or_skip(2000, 2000, PXL_BACKEND_HIDDEN)) return;

    pxl_buf_t pb;
    assert(pxl_backend_begin_frame(&pb) == PXL_SUCCESS);
    assert(pb.width == 2000);
    assert(pb.height == 2000);
    assert(pb.data != NULL);

    assert(pxl_backend_end_frame() == PXL_SUCCESS);
    pxl_backend_deinit();
}

static void
test_pxl_backend_toggle_fullscreen(void) {
    /* Initialize in windowed mode (with HIDDEN to avoid display artifacts) */
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;

    /* Toggle fullscreen should not crash and should return success */
    assert(pxl_backend_toggle_fullscreen() == PXL_SUCCESS);

    /* Toggle back should also succeed */
    assert(pxl_backend_toggle_fullscreen() == PXL_SUCCESS);

    pxl_backend_deinit();
}

static void
test_pxl_backend_get_time_basic(void) {
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;

    double t1 = pxl_backend_get_time();
    /* Time should be non-negative */
    assert(t1 >= 0.0);

    /* Time should be monotonically increasing */
    double t2 = pxl_backend_get_time();
    assert(t2 >= t1);

    pxl_backend_deinit();
}

static void
test_pxl_backend_poll_events_valid_input(void) {
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;

    pxl_input_t input_state = {0};
    pxl_backend_poll_events(&input_state);

    /* No events on a fresh hidden window: no key may be active */
    assert(!pxl_input_state(&input_state, PXL_KEYB_A));
    assert(!pxl_input_state(&input_state, PXL_KEYB_ESCAPE));

    pxl_backend_deinit();
}

static void
test_pxl_backend_frame_flow(void) {
    int w = 100, h = 100;
    if (!init_or_skip(w, h, PXL_BACKEND_HIDDEN)) return;

    pxl_buf_t pb;
    for (int i = 0; i < 5; i++) {
        assert(pxl_backend_begin_frame(&pb) == PXL_SUCCESS);

        /* Validate dimensions on first frame only */
        if (i == 0) {
            assert(pb.width == w);
            assert(pb.height == h);
            assert(pb.stride > 0);
            assert(pb.stride % PXL_BUF_ALIGN == 0);
            assert(pb.data != NULL);
        }

        assert(pxl_backend_end_frame() == PXL_SUCCESS);
    }

    pxl_backend_deinit();
}

static void
test_pxl_backend_has_typed_text_empty(void) {
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;
    assert(!pxl_backend_has_typed_text());
    pxl_backend_deinit();
}

static void
test_pxl_backend_get_typed_text_empty(void) {
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;

    char buf[32];
    int len = pxl_backend_get_typed_text(buf, sizeof(buf));
    assert(len == 0);
    assert(buf[0] == '\0');

    pxl_backend_deinit();
}

static void
test_pxl_backend_get_typed_text_edge_cases(void) {
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;

    char buf[32];
    /* out_text_max_len = 1 (only room for null terminator) */
    assert(pxl_backend_get_typed_text(buf, 1) == 0);
    assert(buf[0] == '\0');

    pxl_backend_deinit();
}

/* Doctest: the typed-text example from backend.h must compile and run */
static void
test_example_pxl_backend_get_typed_text(void) {
    if (!init_or_skip(100, 100, PXL_BACKEND_HIDDEN)) return;

    if (pxl_backend_has_typed_text()) {
        char utf8_buf[32];
        int len = pxl_backend_get_typed_text(utf8_buf, sizeof(utf8_buf));
        if (len > 0) {
            uint32_t rune;
            int consumed = pxl_utf8_decode(utf8_buf, &rune);
            assert(consumed > 0);
        }
    }

    pxl_backend_deinit();
}

int
main(void) {
    pxl_set_log_fn(log_to_stderr);

    test_pxl_backend_init_invalid_params();
    test_pxl_backend_init_fullscreen_zero_size();
    test_pxl_backend_deinit_safety();
    test_pxl_backend_flags();
    test_pxl_backend_get_window_size_basic();
    test_pxl_backend_large_buffer();
    test_pxl_backend_toggle_fullscreen();
    test_pxl_backend_get_time_basic();
    test_pxl_backend_poll_events_valid_input();
    test_pxl_backend_frame_flow();
    test_pxl_backend_has_typed_text_empty();
    test_pxl_backend_get_typed_text_empty();
    test_pxl_backend_get_typed_text_edge_cases();

    /* Doctest of the backend.h example */
    test_example_pxl_backend_get_typed_text();

    return 0;
}
