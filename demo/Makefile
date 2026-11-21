# pxl - Examples

DEMO = demo_pong demo_fontview

PXL_DIR = ${.CURDIR:H}

-include $(PXL_DIR)/config.mk
.include "$(PXL_DIR)/Makefile.inc"

CFLAGS  += $(PXL_CFLAGS)
CFLAGS  += -I.
CFLAGS  += $(CFLAGS_SAN)

LDFLAGS += $(PXL_LDLIBS)

all: $(DEMO)

.for d in $(DEMO)
$(d): $(d).c $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(d).c -o $@ $(LDFLAGS)
.endfor

${DEMO}: $(PXL_HDR)

# The lib has no rule here: always delegate to the parent make, which
# rebuilds it only when missing or stale (pirr FORCE pattern).
.PHONY: FORCE
FORCE:

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

clean:
	rm -f $(DEMO)

.PHONY: all lint clean
