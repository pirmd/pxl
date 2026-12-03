# pxl - Unit tests

TST  = test_buf test_input test_backend test_canvas test_geom test_shape test_blit test_text_basic
TST += test_text test_font test_tileset test_stepper test_app test_timer test_layout
TST += test_color test_err

PXL_DIR = ${.CURDIR:H}

-include $(PXL_DIR)/config.mk
.include "$(PXL_DIR)/Makefile.inc"

CFLAGS  += $(PXL_CFLAGS)
CFLAGS  += -I.
CFLAGS  += $(CFLAGS_SAN)

LDFLAGS += $(PXL_LDLIBS)

# OpenBSD malloc(3) hardening for every test run (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

all: test

test: $(TST)

.for t in $(TST)
$(t): $(t).c $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
	@MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$@ || { echo "$@ FAIL"; exit 1; }
.PHONY: $(t)
.endfor

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

# The lib has no local rule: always delegate to the parent make, which
# rebuilds it only when missing or stale (FORCE pattern).
.PHONY: FORCE
FORCE:

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	@rm -f $(TST)

.PHONY: all test lint clean
