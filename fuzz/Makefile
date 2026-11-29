# pxl - Fuzz harnesses

FUZZ = fuzz_bitmask fuzz_blit fuzz_clip_rect fuzz_color_roundtrip \
       fuzz_layout fuzz_text_bounds fuzz_utf8

PXL_DIR = ${.CURDIR:H}

-include $(PXL_DIR)/config.mk
.include "$(PXL_DIR)/Makefile.inc"

CFLAGS  += $(PXL_CFLAGS)
CFLAGS  += $(CFLAGS_SAN)

LDFLAGS += $(PXL_LDLIBS)

# OpenBSD malloc(3) hardening for every run (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

all: fuzz

fuzz: $(FUZZ)
	@for t in $(FUZZ); do \
		MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$$t >/dev/null || { echo "$$t FAIL"; exit 1; }; \
	done

.for t in $(FUZZ)
$(t): $(t).c $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

${FUZZ}: $(PXL_HDR)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

# The lib has no local rule: always delegate to the parent make, which
# rebuilds it only when missing or stale (FORCE pattern).
.PHONY: FORCE
FORCE:

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	@rm -f $(FUZZ)

.PHONY: all fuzz lint clean
