 /* X11 backend implementation
  *   . Uses XShm for performance, falls back to heap-allocated XImage
  *     if XShm is unavailable (e.g., size too large, SHM limits).
  */

/* struct timespec/clock_gettime are POSIX.1-2008, hidden by glibc under
 * strict -std=c99 without a feature-test macro. Must precede all includes. */
#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/X.h>
#include <X11/keysym.h>
#include <X11/extensions/XShm.h>
#include <X11/XKBlib.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <time.h>
#include <string.h>
#include <locale.h>

#include "backend.h"
#include "input.h"
#include "buf.h"
#include "err.h"

#define ARGB32_DEPTH    32
#define ARGB_RED_MASK   0x00ff0000
#define ARGB_GREEN_MASK 0x0000ff00
#define ARGB_BLUE_MASK  0x000000ff

static struct {
    Display        *display;
    Window          window;
    GC              gc;
    XShmSegmentInfo shm;
    XImage         *img;
    int             width, height;
    bool            uses_shm;
    Atom            wm_delete;
    /* Input method/context: required for correct UTF-8 text input (dead keys,
     * non-Latin1 layouts) */
    XIM             xim;
    XIC             xic;
    /* Text input buffer for typed characters (UTF-8) */
    char            text_buffer[PXL_BACKEND_TEXT_BUFFER_SIZE];
    int             text_buffer_head;
    int             text_buffer_tail;
    int             text_buffer_len;
} g_x11 = {.shm.shmid = -1, .uses_shm = false};

/* X11 error handler for XShmAttach: captures X11 errors during SHM attachment.
 * Returns 0 to ignore the error; we check the result via XShmAttach return
 * value. */
static int
xshm_error_handler(Display *d, XErrorEvent *e) {
    (void)d; (void)e;
    return 0;
}

static bool
select_argb_visual(Display *display, Visual **out_visual, int *out_depth) {
    XVisualInfo vi_tmpl = {
        .class      = TrueColor,
        .depth      = ARGB32_DEPTH,
        .red_mask   = ARGB_RED_MASK,
        .green_mask = ARGB_GREEN_MASK,
        .blue_mask  = ARGB_BLUE_MASK,
    };

    int count = 0;
    XVisualInfo *vi = XGetVisualInfo(display,
        VisualClassMask | VisualDepthMask |
        VisualRedMaskMask | VisualGreenMaskMask | VisualBlueMaskMask,
        &vi_tmpl, &count);

    if (vi && count > 0) {
        *out_visual = vi->visual;
        *out_depth  = vi->depth;
        XFree(vi);
        return true;
    }
    if (vi) XFree(vi);
    return false;
}

static pxl_err_t
init_display(void) {
    /* Required for Xutf8LookupString to produce UTF-8 output and for XIM
     * input */
    setlocale(LC_CTYPE, "");
    XSetLocaleModifiers("");

    g_x11.display = XOpenDisplay(NULL);
    if (!g_x11.display) {
        pxl_log("XOpenDisplay failed");
        return PXL_E_NO_DISPLAY;
    }
    return PXL_SUCCESS;
}

static void
set_window_hints(int w, int h, pxl_backend_flags_t flags) {
    if (!(flags & PXL_BACKEND_RESIZABLE)) {
        XSizeHints hints = {.flags = PMinSize | PMaxSize,
                            .min_width = w, .max_width = w,
                            .min_height = h, .max_height = h};
        XSetWMNormalHints(g_x11.display, g_x11.window, &hints);
    }
}

static bool
init_window(const char *title, int w, int h, pxl_backend_flags_t flags) {
    /* Pick an ARGB TrueColor visual so we match PXL's native pixel format. */
    Visual *visual = NULL;
    int depth = 0;
    if (!select_argb_visual(g_x11.display, &visual, &depth)) return false;

    int scr = DefaultScreen(g_x11.display);
    Window root = RootWindow(g_x11.display, scr);
    Colormap cmap = XCreateColormap(g_x11.display, root, visual, AllocNone);

    XSetWindowAttributes attrs = {
        .colormap = cmap,
        .background_pixel = 0,
        .border_pixel = 0,
    };

    int x = 0, y = 0;
    if (flags & PXL_BACKEND_CENTERED) {
        x = (DisplayWidth(g_x11.display, scr) - w) / 2;
        y = (DisplayHeight(g_x11.display, scr) - h) / 2;
    }

    g_x11.window = XCreateWindow(
        g_x11.display, root,
        x, y, (unsigned int)w, (unsigned int)h, 0u,
        depth, InputOutput, visual,
        CWColormap | CWBackPixel | CWBorderPixel,
        &attrs
    );
    if (!g_x11.window) return false;

    XStoreName(g_x11.display, g_x11.window, title);
    XSelectInput(g_x11.display, g_x11.window,
        ExposureMask | KeyPressMask | KeyReleaseMask |
        ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
        StructureNotifyMask | EnterWindowMask | LeaveWindowMask | FocusChangeMask);

    set_window_hints(w, h, flags);

    XkbSetDetectableAutoRepeat(g_x11.display, True, NULL);

    /* Set up WM_DELETE_WINDOW protocol */
    g_x11.wm_delete = XInternAtom(g_x11.display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g_x11.display, g_x11.window, &g_x11.wm_delete, 1);

    g_x11.width = w;
    g_x11.height = h;
    return true;
}

static bool
init_input_method(void) {
    g_x11.xim = XOpenIM(g_x11.display, NULL, NULL, NULL);
    if (!g_x11.xim) return false;

    g_x11.xic = XCreateIC(g_x11.xim,
        XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
        XNClientWindow, g_x11.window,
        XNFocusWindow, g_x11.window,
        NULL);
    if (!g_x11.xic) return false;
    return true;
}

/* Allocates rendering buffer for given dimensions.
 * Tries XShm first (fast), falls back to heap-allocated XImage (always
 * available). */
static bool
resize_render(int w, int h) {
    XImage *old_img = g_x11.img;
    XShmSegmentInfo old_shm = g_x11.shm;
    bool old_uses_shm = g_x11.uses_shm;

    g_x11.uses_shm = false;
    g_x11.img = NULL;
    g_x11.shm.shmid = -1;
    g_x11.shm.shmaddr = NULL;

    /* Try XShm */
    Visual *visual = NULL;
    int depth = 0;
    if (!select_argb_visual(g_x11.display, &visual, &depth)) {
        pxl_log("Failed to select ARGB visual");
        goto fallback;
    }

    g_x11.img = XShmCreateImage(g_x11.display, visual, (unsigned int)depth,
                               ZPixmap, NULL, &g_x11.shm, (unsigned int)w, (unsigned int)h);
    if (!g_x11.img) {
        pxl_log("XShmCreateImage failed");
        goto fallback;
    }

    if (g_x11.img->bytes_per_line % (int)sizeof(pxl_t) != 0) {
        pxl_log("XShm image bytes_per_line not aligned");
        XDestroyImage(g_x11.img);
        g_x11.img = NULL;
        goto fallback;
    }

    /* Prevent integer overflow in shared memory size calculation */
    if (g_x11.img->bytes_per_line > INT_MAX / h) {
        pxl_log("Shared memory size would overflow");
        XDestroyImage(g_x11.img);
        g_x11.img = NULL;
        goto fallback;
    }

    size_t shm_size = (size_t)g_x11.img->bytes_per_line * (size_t)h;
    g_x11.shm.shmid = shmget(IPC_PRIVATE, shm_size, IPC_CREAT | 0777);
    if (g_x11.shm.shmid < 0) {
        pxl_log("shmget failed");
        goto fallback;
    }

    g_x11.shm.shmaddr = g_x11.img->data = shmat(g_x11.shm.shmid, 0, 0);
    if (g_x11.shm.shmaddr == (char *)-1) {
        pxl_log("shmat failed");
        goto fallback;
    }

    /* Set up error handler for XShmAttach */
    int (*old_handler)(Display *, XErrorEvent *) = XSetErrorHandler(xshm_error_handler);
    bool attach_ok = XShmAttach(g_x11.display, &g_x11.shm);
    XSync(g_x11.display, False);
    XSetErrorHandler(old_handler);

    if (attach_ok) {
        g_x11.shm.readOnly = False;
        g_x11.uses_shm = true;
        goto cleanup_old;
    }

    /* Clean up SHM resources before fallback */
    if (g_x11.shm.shmaddr && g_x11.shm.shmaddr != (char *)-1) {
        shmdt(g_x11.shm.shmaddr);
    }
    if (g_x11.shm.shmid != -1) {
        shmctl(g_x11.shm.shmid, IPC_RMID, NULL);
    }
    XDestroyImage(g_x11.img);
    g_x11.img = NULL;

fallback:
    /* Fallback: heap-allocated XImage */
    pxl_log("XShm unavailable, falling back to standard XImage");
    size_t buf_size = (size_t)w * (size_t)h * sizeof(pxl_t);
    void *data = malloc(buf_size);
    if (!data) goto fail;

    g_x11.img = XCreateImage(g_x11.display, visual, (unsigned int)depth,
                            ZPixmap, 0, (char *)data, (unsigned int)w, (unsigned int)h, 32, 0);
    if (!g_x11.img) {
        free(data);
        goto fail;
    }

cleanup_old:
    if (old_img) {
        if (old_uses_shm) {
            XShmDetach(g_x11.display, &old_shm);
            XSync(g_x11.display, False);
            if (old_shm.shmaddr && old_shm.shmaddr != (char *)-1) {
                shmdt(old_shm.shmaddr);
            }
            if (old_shm.shmid != -1) {
                shmctl(old_shm.shmid, IPC_RMID, NULL);
            }
        } else {
            free(old_img->data);
        }
        XDestroyImage(old_img);
    }
    return true;

fail:
    g_x11.img = old_img;
    g_x11.shm = old_shm;
    g_x11.uses_shm = old_uses_shm;
    return false;
}

static bool
init_render(int w, int h, pxl_backend_flags_t flags) {
    /* Map window (required for XShmAttach) */
    XMapWindow(g_x11.display, g_x11.window);
    XSync(g_x11.display, False);

    if (!resize_render(w, h)) goto fail;

    g_x11.gc = XCreateGC(g_x11.display, g_x11.window, 0, NULL);
    if (!g_x11.gc) {
        pxl_log("XCreateGC failed");
        goto fail;
    }

    /* Apply visibility/fullscreen */
    if (flags & PXL_BACKEND_HIDDEN) {
        XUnmapWindow(g_x11.display, g_x11.window);
        XSync(g_x11.display, False);
    }

    /* Fullscreen via EWMH */
    if (flags & PXL_BACKEND_FULLSCREEN) {
        Atom wm_state = XInternAtom(g_x11.display, "_NET_WM_STATE", False);
        Atom fullscreen_atom = XInternAtom(g_x11.display, "_NET_WM_STATE_FULLSCREEN", False);

        XEvent e = {.xclient = {
            .type = ClientMessage,
            .serial = 0,
            .send_event = True,
            .display = g_x11.display,
            .window = g_x11.window,
            .message_type = wm_state,
            .format = 32,
            .data.l = {1L, (long)fullscreen_atom, 0L, 0L, 0L}
        }};
        XSendEvent(g_x11.display, RootWindow(g_x11.display, DefaultScreen(g_x11.display)),
                  False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
    }

    XFlush(g_x11.display);
    return true;

fail:
    return false;
}


static void
deinit_render(void) {
    if (g_x11.img) {
        if (g_x11.uses_shm && g_x11.shm.shmid != -1) {
            XShmDetach(g_x11.display, &g_x11.shm);
            if (g_x11.shm.shmaddr && g_x11.shm.shmaddr != (char *)-1) {
                shmdt(g_x11.shm.shmaddr);
            }
            shmctl(g_x11.shm.shmid, IPC_RMID, NULL);
            g_x11.shm.shmid = -1;
        } else if (!g_x11.uses_shm) {
            /* Free malloc'd data from fallback */
            free(g_x11.img->data);
        }
        XDestroyImage(g_x11.img);
        g_x11.img = NULL;
    }
    if (g_x11.gc) {
        XFreeGC(g_x11.display, g_x11.gc);
        g_x11.gc = 0;
    }
    g_x11.uses_shm = false;
}

static void
deinit_input_method(void) {
    if (g_x11.xic) {
        XDestroyIC(g_x11.xic);
        g_x11.xic = NULL;
    }
    if (g_x11.xim) {
        XCloseIM(g_x11.xim);
        g_x11.xim = NULL;
    }
}

static void
deinit_window(void) {
    if (g_x11.window) {
        XDestroyWindow(g_x11.display, g_x11.window);
        g_x11.window = 0;
    }
}

static void
deinit_display(void) {
    if (!g_x11.display) return;
    XCloseDisplay(g_x11.display);
    g_x11.display = NULL;
}

pxl_err_t
pxl_backend_init(const char *title, int w, int h, pxl_backend_flags_t flags) {
    pxl_backend_deinit();

    if (!title) {
        return PXL_E_INVALID_PARAM;
    }

    /* Non-fullscreen mode requires positive w and h */
    if (!(flags & PXL_BACKEND_FULLSCREEN) && (w <= 0 || h <= 0)) {
        return PXL_E_INVALID_PARAM;
    }

    if (!g_x11.display) {
        pxl_err_t e = init_display();
        if (e != PXL_SUCCESS) return e;
    }

    if (flags & PXL_BACKEND_FULLSCREEN) {
        int scr = DefaultScreen(g_x11.display);
        w = DisplayWidth(g_x11.display, scr);
        h = DisplayHeight(g_x11.display, scr);
        /* Ensure we got valid dimensions */
        if (w <= 0 || h <= 0) return PXL_E_BACKEND_INIT;
    }

    if (!init_window(title, w, h, flags))            goto fail;
    if (!init_input_method())                        goto fail;
    if (!init_render(w, h, flags))                    goto fail;

    return PXL_SUCCESS;

fail:
    pxl_backend_deinit();
    return PXL_E_BACKEND_INIT;
}

void
pxl_backend_deinit(void) {
    if (!g_x11.display) return;

    /* Teardown in reverse order of init */
    deinit_render();
    deinit_input_method();
    deinit_window();
    deinit_display();

    g_x11.text_buffer_len = 0;
    g_x11.text_buffer_head = 0;
    g_x11.text_buffer_tail = 0;
    g_x11.width = 0;
    g_x11.height = 0;
    g_x11.shm.shmid = -1;
    g_x11.uses_shm = false;
    memset(g_x11.text_buffer, 0, sizeof(g_x11.text_buffer));
}

pxl_err_t
pxl_backend_begin_frame(pxl_buf_t *out_pb) {
    assert(out_pb);
    assert(g_x11.display && g_x11.img && g_x11.img->data);
    assert(g_x11.width > 0 && g_x11.height > 0);
    assert(g_x11.img->bytes_per_line % (int)sizeof(pxl_t) == 0);

    out_pb->width  = g_x11.width;
    out_pb->height = g_x11.height;
    out_pb->stride = g_x11.img->bytes_per_line / (int)sizeof(pxl_t);
    out_pb->data   = (pxl_t *)g_x11.img->data;

    return PXL_SUCCESS;
}

pxl_err_t
pxl_backend_end_frame(void) {
    assert(g_x11.display && g_x11.img && g_x11.img->data);

    if (g_x11.uses_shm) {
        Bool success = XShmPutImage(g_x11.display, g_x11.window, g_x11.gc,
                                    g_x11.img, 0, 0, 0, 0, (unsigned int)g_x11.width, (unsigned int)g_x11.height,
                                    False);
        XSync(g_x11.display, False);
        if (!success) {
            pxl_log("XShmPutImage failed");
            return PXL_E_BACKEND_FRAME;
        }
    } else {
        XPutImage(g_x11.display, g_x11.window, g_x11.gc, g_x11.img,
                 0, 0, 0, 0, (unsigned int)g_x11.width, (unsigned int)g_x11.height);
        XSync(g_x11.display, False);
    }
    return PXL_SUCCESS;
}

double
pxl_backend_get_time(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Positional mapping: key codes follow QWERTY physical positions (see
 * input.h), independent of the OS layout. On Linux the X server uses evdev
 * keycodes (keycode = evdev code + 8), so translate by keycode; keysyms are
 * only a fallback for servers with a different keycode base. */
static pxl_input_code_t
x11_keycode_to_pxl_input_code(const unsigned int kc) {
    switch (kc) {
        case 9: return PXL_KEYB_ESCAPE;   /* evdev 1 */
        case 10: return PXL_KEYB_1;   /* evdev 2 */
        case 11: return PXL_KEYB_2;   /* evdev 3 */
        case 12: return PXL_KEYB_3;   /* evdev 4 */
        case 13: return PXL_KEYB_4;   /* evdev 5 */
        case 14: return PXL_KEYB_5;   /* evdev 6 */
        case 15: return PXL_KEYB_6;   /* evdev 7 */
        case 16: return PXL_KEYB_7;   /* evdev 8 */
        case 17: return PXL_KEYB_8;   /* evdev 9 */
        case 18: return PXL_KEYB_9;   /* evdev 10 */
        case 19: return PXL_KEYB_0;   /* evdev 11 */
        case 20: return PXL_KEYB_MINUS;   /* evdev 12 */
        case 21: return PXL_KEYB_EQUAL;   /* evdev 13 */
        case 22: return PXL_KEYB_BACKSPACE;   /* evdev 14 */
        case 23: return PXL_KEYB_TAB;   /* evdev 15 */
        case 24: return PXL_KEYB_Q;   /* evdev 16 */
        case 25: return PXL_KEYB_W;   /* evdev 17 */
        case 26: return PXL_KEYB_E;   /* evdev 18 */
        case 27: return PXL_KEYB_R;   /* evdev 19 */
        case 28: return PXL_KEYB_T;   /* evdev 20 */
        case 29: return PXL_KEYB_Y;   /* evdev 21 */
        case 30: return PXL_KEYB_U;   /* evdev 22 */
        case 31: return PXL_KEYB_I;   /* evdev 23 */
        case 32: return PXL_KEYB_O;   /* evdev 24 */
        case 33: return PXL_KEYB_P;   /* evdev 25 */
        case 34: return PXL_KEYB_LEFT_BRACKET;   /* evdev 26 */
        case 35: return PXL_KEYB_RIGHT_BRACKET;   /* evdev 27 */
        case 36: return PXL_KEYB_ENTER;   /* evdev 28 */
        case 37: return PXL_KEYB_LCTRL;   /* evdev 29 */
        case 38: return PXL_KEYB_A;   /* evdev 30 */
        case 39: return PXL_KEYB_S;   /* evdev 31 */
        case 40: return PXL_KEYB_D;   /* evdev 32 */
        case 41: return PXL_KEYB_F;   /* evdev 33 */
        case 42: return PXL_KEYB_G;   /* evdev 34 */
        case 43: return PXL_KEYB_H;   /* evdev 35 */
        case 44: return PXL_KEYB_J;   /* evdev 36 */
        case 45: return PXL_KEYB_K;   /* evdev 37 */
        case 46: return PXL_KEYB_L;   /* evdev 38 */
        case 47: return PXL_KEYB_SEMICOLON;   /* evdev 39 */
        case 48: return PXL_KEYB_APOSTROPHE;   /* evdev 40 */
        case 49: return PXL_KEYB_GRAVE_ACCENT;   /* evdev 41 */
        case 50: return PXL_KEYB_LSHIFT;   /* evdev 42 */
        case 51: return PXL_KEYB_BACKSLASH;   /* evdev 43 */
        case 52: return PXL_KEYB_Z;   /* evdev 44 */
        case 53: return PXL_KEYB_X;   /* evdev 45 */
        case 54: return PXL_KEYB_C;   /* evdev 46 */
        case 55: return PXL_KEYB_V;   /* evdev 47 */
        case 56: return PXL_KEYB_B;   /* evdev 48 */
        case 57: return PXL_KEYB_N;   /* evdev 49 */
        case 58: return PXL_KEYB_M;   /* evdev 50 */
        case 59: return PXL_KEYB_COMMA;   /* evdev 51 */
        case 60: return PXL_KEYB_PERIOD;   /* evdev 52 */
        case 61: return PXL_KEYB_SLASH;   /* evdev 53 */
        case 62: return PXL_KEYB_RSHIFT;   /* evdev 54 */
        case 63: return PXL_KEYB_KP_MULTIPLY;   /* evdev 55 */
        case 64: return PXL_KEYB_LALT;   /* evdev 56 */
        case 65: return PXL_KEYB_SPACE;   /* evdev 57 */
        case 67: return PXL_KEYB_F1;   /* evdev 59 */
        case 68: return PXL_KEYB_F2;   /* evdev 60 */
        case 69: return PXL_KEYB_F3;   /* evdev 61 */
        case 70: return PXL_KEYB_F4;   /* evdev 62 */
        case 71: return PXL_KEYB_F5;   /* evdev 63 */
        case 72: return PXL_KEYB_F6;   /* evdev 64 */
        case 73: return PXL_KEYB_F7;   /* evdev 65 */
        case 74: return PXL_KEYB_F8;   /* evdev 66 */
        case 75: return PXL_KEYB_F9;   /* evdev 67 */
        case 76: return PXL_KEYB_F10;   /* evdev 68 */
        case 79: return PXL_KEYB_KP_7;   /* evdev 71 */
        case 80: return PXL_KEYB_KP_8;   /* evdev 72 */
        case 81: return PXL_KEYB_KP_9;   /* evdev 73 */
        case 82: return PXL_KEYB_KP_SUBTRACT;   /* evdev 74 */
        case 83: return PXL_KEYB_KP_4;   /* evdev 75 */
        case 84: return PXL_KEYB_KP_5;   /* evdev 76 */
        case 85: return PXL_KEYB_KP_6;   /* evdev 77 */
        case 86: return PXL_KEYB_KP_ADD;   /* evdev 78 */
        case 87: return PXL_KEYB_KP_1;   /* evdev 79 */
        case 88: return PXL_KEYB_KP_2;   /* evdev 80 */
        case 89: return PXL_KEYB_KP_3;   /* evdev 81 */
        case 90: return PXL_KEYB_KP_0;   /* evdev 82 */
        case 91: return PXL_KEYB_KP_DECIMAL;   /* evdev 83 */
        case 95: return PXL_KEYB_F11;   /* evdev 87 */
        case 96: return PXL_KEYB_F12;   /* evdev 88 */
        case 104: return PXL_KEYB_KP_ENTER;   /* evdev 96 */
        case 105: return PXL_KEYB_RCTRL;   /* evdev 97 */
        case 106: return PXL_KEYB_KP_DIVIDE;   /* evdev 98 */
        case 108: return PXL_KEYB_RALT;   /* evdev 100 */
        case 110: return PXL_KEYB_HOME;   /* evdev 102 */
        case 111: return PXL_KEYB_UP;   /* evdev 103 */
        case 112: return PXL_KEYB_PAGE_UP;   /* evdev 104 */
        case 113: return PXL_KEYB_LEFT;   /* evdev 105 */
        case 114: return PXL_KEYB_RIGHT;   /* evdev 106 */
        case 115: return PXL_KEYB_END;   /* evdev 107 */
        case 116: return PXL_KEYB_DOWN;   /* evdev 108 */
        case 117: return PXL_KEYB_PAGE_DOWN;   /* evdev 109 */
        case 118: return PXL_KEYB_INSERT;   /* evdev 110 */
        case 119: return PXL_KEYB_DELETE;   /* evdev 111 */
        case 125: return PXL_KEYB_KP_EQUAL;   /* evdev 117 */
        case 133: return PXL_KEYB_LSUPER;   /* evdev 125 */
        case 134: return PXL_KEYB_RSUPER;   /* evdev 126 */
        default: return PXL_IN_UNKNOWN;
    }
}

static pxl_input_code_t
x11_keysym_to_pxl_input_code(const KeySym sym) {
    switch (sym) {
        case XK_Escape: return PXL_KEYB_ESCAPE;
        case XK_Return: return PXL_KEYB_ENTER;
        case XK_Tab: return PXL_KEYB_TAB;
        case XK_BackSpace: return PXL_KEYB_BACKSPACE;
        case XK_Insert: return PXL_KEYB_INSERT;
        case XK_Delete: return PXL_KEYB_DELETE;
        case XK_Home: return PXL_KEYB_HOME;
        case XK_End: return PXL_KEYB_END;
        case XK_Page_Up: return PXL_KEYB_PAGE_UP;
        case XK_Page_Down: return PXL_KEYB_PAGE_DOWN;

        case XK_Up: return PXL_KEYB_UP;
        case XK_Down: return PXL_KEYB_DOWN;
        case XK_Left: return PXL_KEYB_LEFT;
        case XK_Right: return PXL_KEYB_RIGHT;

        case XK_Shift_L: return PXL_KEYB_LSHIFT;
        case XK_Shift_R: return PXL_KEYB_RSHIFT;
        case XK_Control_L: return PXL_KEYB_LCTRL;
        case XK_Control_R: return PXL_KEYB_RCTRL;
        case XK_Alt_L: return PXL_KEYB_LALT;
        case XK_Alt_R: return PXL_KEYB_RALT;
        case XK_Super_L: return PXL_KEYB_LSUPER;
        case XK_Super_R: return PXL_KEYB_RSUPER;

        case XK_space: return PXL_KEYB_SPACE;
        case XK_comma: return PXL_KEYB_COMMA;
        case XK_period: return PXL_KEYB_PERIOD;
        case XK_slash: case XK_question: return PXL_KEYB_SLASH;
        case XK_semicolon: case XK_colon: return PXL_KEYB_SEMICOLON;
        case XK_equal: case XK_plus: return PXL_KEYB_EQUAL;
        case XK_minus: return PXL_KEYB_MINUS;
        case XK_bracketleft: return PXL_KEYB_LEFT_BRACKET;
        case XK_backslash: return PXL_KEYB_BACKSLASH;
        case XK_bracketright: return PXL_KEYB_RIGHT_BRACKET;
        case XK_grave: return PXL_KEYB_GRAVE_ACCENT;

        /* Numbers: 0-9 with AZERTY/US/Shift/AltGr variants */
        case XK_0: case XK_parenright: case XK_agrave: return PXL_KEYB_0;
        case XK_1: case XK_exclam: case XK_ampersand: return PXL_KEYB_1;
        case XK_2: case XK_at: case XK_eacute: return PXL_KEYB_2;
        case XK_3: case XK_numbersign: case XK_quotedbl: return PXL_KEYB_3;
        case XK_4: case XK_dollar: case XK_apostrophe: return PXL_KEYB_4;
        case XK_5: case XK_percent: case XK_parenleft: return PXL_KEYB_5;
        case XK_6: case XK_asciicircum: return PXL_KEYB_6;
        case XK_7: case XK_egrave: return PXL_KEYB_7;
        case XK_8: case XK_asterisk: case XK_underscore: return PXL_KEYB_8;
        case XK_9: case XK_ccedilla: return PXL_KEYB_9;

        case XK_a: case XK_A: return PXL_KEYB_A;
        case XK_b: case XK_B: return PXL_KEYB_B;
        case XK_c: case XK_C: return PXL_KEYB_C;
        case XK_d: case XK_D: return PXL_KEYB_D;
        case XK_e: case XK_E: return PXL_KEYB_E;
        case XK_f: case XK_F: return PXL_KEYB_F;
        case XK_g: case XK_G: return PXL_KEYB_G;
        case XK_h: case XK_H: return PXL_KEYB_H;
        case XK_i: case XK_I: return PXL_KEYB_I;
        case XK_j: case XK_J: return PXL_KEYB_J;
        case XK_k: case XK_K: return PXL_KEYB_K;
        case XK_l: case XK_L: return PXL_KEYB_L;
        case XK_m: case XK_M: return PXL_KEYB_M;
        case XK_n: case XK_N: return PXL_KEYB_N;
        case XK_o: case XK_O: return PXL_KEYB_O;
        case XK_p: case XK_P: return PXL_KEYB_P;
        case XK_q: case XK_Q: return PXL_KEYB_Q;
        case XK_r: case XK_R: return PXL_KEYB_R;
        case XK_s: case XK_S: return PXL_KEYB_S;
        case XK_t: case XK_T: return PXL_KEYB_T;
        case XK_u: case XK_U: return PXL_KEYB_U;
        case XK_v: case XK_V: return PXL_KEYB_V;
        case XK_w: case XK_W: return PXL_KEYB_W;
        case XK_x: case XK_X: return PXL_KEYB_X;
        case XK_y: case XK_Y: return PXL_KEYB_Y;
        case XK_z: case XK_Z: return PXL_KEYB_Z;

        case XK_F1: return PXL_KEYB_F1; case XK_F2: return PXL_KEYB_F2; case XK_F3: return PXL_KEYB_F3;
        case XK_F4: return PXL_KEYB_F4; case XK_F5: return PXL_KEYB_F5; case XK_F6: return PXL_KEYB_F6;
        case XK_F7: return PXL_KEYB_F7; case XK_F8: return PXL_KEYB_F8; case XK_F9: return PXL_KEYB_F9;
        case XK_F10: return PXL_KEYB_F10; case XK_F11: return PXL_KEYB_F11; case XK_F12: return PXL_KEYB_F12;
        case XK_F13: return PXL_KEYB_F13; case XK_F14: return PXL_KEYB_F14; case XK_F15: return PXL_KEYB_F15;
        case XK_F16: return PXL_KEYB_F16; case XK_F17: return PXL_KEYB_F17; case XK_F18: return PXL_KEYB_F18;
        case XK_F19: return PXL_KEYB_F19; case XK_F20: return PXL_KEYB_F20; case XK_F21: return PXL_KEYB_F21;
        case XK_F22: return PXL_KEYB_F22; case XK_F23: return PXL_KEYB_F23; case XK_F24: return PXL_KEYB_F24;

        case XK_KP_0: return PXL_KEYB_KP_0; case XK_KP_1: return PXL_KEYB_KP_1; case XK_KP_2: return PXL_KEYB_KP_2;
        case XK_KP_3: return PXL_KEYB_KP_3; case XK_KP_4: return PXL_KEYB_KP_4; case XK_KP_5: return PXL_KEYB_KP_5;
        case XK_KP_6: return PXL_KEYB_KP_6; case XK_KP_7: return PXL_KEYB_KP_7; case XK_KP_8: return PXL_KEYB_KP_8;
        case XK_KP_9: return PXL_KEYB_KP_9;
        case XK_KP_Decimal: return PXL_KEYB_KP_DECIMAL;
        case XK_KP_Divide: return PXL_KEYB_KP_DIVIDE;
        case XK_KP_Multiply: return PXL_KEYB_KP_MULTIPLY;
        case XK_KP_Subtract: return PXL_KEYB_KP_SUBTRACT;
        case XK_KP_Add: return PXL_KEYB_KP_ADD;
        case XK_KP_Enter: return PXL_KEYB_KP_ENTER;
        case XK_KP_Equal: return PXL_KEYB_KP_EQUAL;

        default: return PXL_IN_UNKNOWN;
    }
}

static pxl_input_code_t
x11_button_to_pxl_input_code(const unsigned int button) {
    switch (button) {
        case Button1: return PXL_MOUSE_LEFT;
        case Button2: return PXL_MOUSE_MIDDLE;
        case Button3: return PXL_MOUSE_RIGHT;
        default: return PXL_IN_UNKNOWN;
    }
}

static void
process_x11_event(XEvent *event, pxl_input_t *in) {
    switch (event->type) {
        case ClientMessage:
            if ((Atom)event->xclient.data.l[0] == g_x11.wm_delete) {
                pxl_input_set(in, PXL_WM_QUIT);
            }
            break;

        case KeyPress: {
            pxl_input_code_t code = x11_keycode_to_pxl_input_code(event->xkey.keycode);
            if (code == PXL_IN_UNKNOWN)
                code = x11_keysym_to_pxl_input_code(XLookupKeysym(&event->xkey, 0));
            pxl_input_set(in, code);

            if (!g_x11.xic) return;

            /* Get UTF-8 text */
            char buf[32];
            KeySym keysym_return;
            Status status;
            int len = Xutf8LookupString(g_x11.xic, &event->xkey, buf, sizeof(buf) - 1,
                                         &keysym_return, &status);
            if (len > 0 && (status == XLookupChars || status == XLookupBoth)) {
                /* Circular buffer: handle wrap-around */
                int free_space = PXL_BACKEND_TEXT_BUFFER_SIZE - g_x11.text_buffer_len;

                if (len > free_space) {
                    /* Buffer full: drop oldest characters to make room */
                    int excess = len - free_space;
                    g_x11.text_buffer_tail = (g_x11.text_buffer_tail + excess) % PXL_BACKEND_TEXT_BUFFER_SIZE;
                    g_x11.text_buffer_len = PXL_BACKEND_TEXT_BUFFER_SIZE;
                }

                /* Copy new text, handling wrap-around */
                int first_chunk = PXL_BACKEND_TEXT_BUFFER_SIZE - g_x11.text_buffer_head;
                if (len <= first_chunk) {
                    memcpy(g_x11.text_buffer + g_x11.text_buffer_head, buf, (size_t)len);
                } else {
                    memcpy(g_x11.text_buffer + g_x11.text_buffer_head, buf, (size_t)first_chunk);
                    memcpy(g_x11.text_buffer, buf + first_chunk, (size_t)(len - first_chunk));
                }

                g_x11.text_buffer_head = (g_x11.text_buffer_head + len) % PXL_BACKEND_TEXT_BUFFER_SIZE;
                g_x11.text_buffer_len += len;
            }
            break;
        }

        case KeyRelease: {
            pxl_input_code_t code = x11_keycode_to_pxl_input_code(event->xkey.keycode);
            if (code == PXL_IN_UNKNOWN)
                code = x11_keysym_to_pxl_input_code(XLookupKeysym(&event->xkey, 0));
            pxl_input_unset(in, code);
            break;
        }

        case ButtonPress: {
            pxl_input_code_t b = x11_button_to_pxl_input_code(event->xbutton.button);
            if (b != PXL_IN_UNKNOWN) {
                pxl_input_set(in, b);
            } else if (event->xbutton.button == 4) {
                in->mouse_wheel_y += 1;
            } else if (event->xbutton.button == 5) {
                in->mouse_wheel_y -= 1;
            } else if (event->xbutton.button == 6) {
                in->mouse_wheel_x -= 1;
            } else if (event->xbutton.button == 7) {
                in->mouse_wheel_x += 1;
            }
            break;
        }

        case ButtonRelease:
            pxl_input_unset(in, x11_button_to_pxl_input_code(event->xbutton.button));
            break;

        case MotionNotify:
            in->mouse_x = event->xmotion.x;
            in->mouse_y = event->xmotion.y;
            break;

        case EnterNotify:
            pxl_input_unset(in, PXL_WM_MOUSE_FOCUS_LOST);
            in->mouse_x = event->xcrossing.x;
            in->mouse_y = event->xcrossing.y;
            break;

        case LeaveNotify:
            pxl_input_set(in, PXL_WM_MOUSE_FOCUS_LOST);
            break;

        case FocusIn:
            pxl_input_unset(in, PXL_WM_FOCUS_LOST);
            if (g_x11.xic) XSetICFocus(g_x11.xic);
            break;

        case FocusOut:
            pxl_input_set(in, PXL_WM_FOCUS_LOST);
            if (g_x11.xic) XUnsetICFocus(g_x11.xic);
            break;

        case ConfigureNotify: {
            int new_w = event->xconfigure.width;
            int new_h = event->xconfigure.height;

            /* Resize render buffer */
            if (resize_render(new_w, new_h)) {
                g_x11.width = new_w;
                g_x11.height = new_h;
                pxl_input_set(in, PXL_WM_RESIZE);
            } else {
                pxl_log("Resize failed - ignoring resize event");
            }
            break;
        }
    }
}

void
pxl_backend_poll_events(pxl_input_t *in) {
    assert(in);

    XEvent event;
    while (XPending(g_x11.display)) {
        XNextEvent(g_x11.display, &event);
        if (XFilterEvent(&event, None)) continue;
        process_x11_event(&event, in);
    }
}

void
pxl_backend_wait_events(pxl_input_t *in) {
    assert(in);

    XEvent event;
    XNextEvent(g_x11.display, &event);
    if (!XFilterEvent(&event, None)) {
        process_x11_event(&event, in);
    }
    pxl_backend_poll_events(in);
}

bool
pxl_backend_has_typed_text(void) {
    return g_x11.text_buffer_len > 0;
}

int
pxl_backend_get_typed_text(char *out_text, int out_text_max_len) {
    assert(out_text);
    assert(out_text_max_len > 0);

    if (g_x11.text_buffer_len == 0) {
        out_text[0] = '\0';
        return 0;
    }

    int copy_len = (g_x11.text_buffer_len < out_text_max_len)
        ? g_x11.text_buffer_len
        : out_text_max_len - 1;

    if (copy_len <= 0) {
        out_text[0] = '\0';
        return 0;
    }

    /* Read from circular buffer, handling wrap-around */
    if (g_x11.text_buffer_tail + copy_len <= PXL_BACKEND_TEXT_BUFFER_SIZE) {
        memcpy(out_text, g_x11.text_buffer + g_x11.text_buffer_tail, (size_t)copy_len);
    } else {
        int first_chunk = PXL_BACKEND_TEXT_BUFFER_SIZE - g_x11.text_buffer_tail;
        memcpy(out_text, g_x11.text_buffer + g_x11.text_buffer_tail, (size_t)first_chunk);
        memcpy(out_text + first_chunk, g_x11.text_buffer, (size_t)(copy_len - first_chunk));
    }

    out_text[copy_len] = '\0';

    g_x11.text_buffer_tail = (g_x11.text_buffer_tail + copy_len) % PXL_BACKEND_TEXT_BUFFER_SIZE;
    g_x11.text_buffer_len -= copy_len;

    return copy_len;
}

void
pxl_backend_get_window_size(int *out_w, int *out_h) {
    assert(out_w && out_h);
    *out_w = g_x11.width;
    *out_h = g_x11.height;
}

pxl_err_t
pxl_backend_toggle_fullscreen(void) {
    Atom wm_state = XInternAtom(g_x11.display, "_NET_WM_STATE", False);
    Atom fullscreen_atom = XInternAtom(g_x11.display, "_NET_WM_STATE_FULLSCREEN", False);

    XEvent e = {.xclient = {
        .type = ClientMessage,
        .serial = 0,
        .send_event = True,
        .display = g_x11.display,
        .window = g_x11.window,
        .message_type = wm_state,
        .format = 32,
        .data.l = {2L, (long)fullscreen_atom, 0, 0, 0}  /* 2 = _NET_WM_STATE_TOGGLE */
    }};

    XSendEvent(g_x11.display, RootWindow(g_x11.display, DefaultScreen(g_x11.display)),
               False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
    XFlush(g_x11.display);
    return PXL_SUCCESS;
}
