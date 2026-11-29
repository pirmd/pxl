# pxl - Minimal 2D Graphics Library

LIB = libpxl.a

SRC = err.c buf.c shape.c blit.c text_basic.c text.c tileset.c

-include config.mk
.include "Makefile.inc"
SRC    += $(PXL_BACKEND_SRC)
CFLAGS += $(PXL_CFLAGS)
CFLAGS += $(CFLAGS_SAN)

all: $(LIB)

OBJ = ${SRC:.c=.o}

$(LIB): $(OBJ)
	rm -f $@
	ar rcs $@ $(OBJ)

${OBJ}: $(PXL_HDR)

lint:
	shellcheck -s sh *.sh
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(PXL_HDR)
	$(MAKE) -C test lint
	$(MAKE) -C fuzz lint
	$(MAKE) -C demo lint
	$(MAKE) -C tool lint

test: $(LIB)
	$(MAKE) -C test test

fuzz: $(LIB)
	$(MAKE) -C fuzz fuzz

# Display backends smoke-tested by `make check`.
PXL_CHECK_BACKENDS ?= x11 sdl

# check: full gate (check.sh): lint + tests + fuzz + demos + tools on the null
# backend, plus smoke tests of $(PXL_CHECK_BACKENDS).
check:
	@PXL_CHECK_BACKENDS="$(PXL_CHECK_BACKENDS)" sh ./check.sh

demo: $(LIB)
	$(MAKE) -C demo

tool:
	$(MAKE) -C tool

# Vendoring snapshot: source tarball to drop into a consumer's vendor/pxl
# (see README "Vendoring"). One backend only, per PXL_BACKEND.
GIT_COMMIT != git rev-parse --short HEAD 2>/dev/null || echo dev
DIST       = pxl-$(GIT_COMMIT)-$(PXL_BACKEND)
DIST_FILES = LICENSE README Makefile Makefile.inc pxl.mk config.mk.example $(SRC) $(PXL_HDR)

dist:
	mkdir -p $(DIST)
	cp $(DIST_FILES) $(DIST)/
	tar -czf $(DIST).tar.gz $(DIST)
	rm -f $(DIST)/*
	rmdir $(DIST)


clean:
	rm -f *.o $(LIB) pxl-*.tar.gz
	$(MAKE) -C test clean
	$(MAKE) -C fuzz clean
	$(MAKE) -C demo clean
	$(MAKE) -C tool clean

.PHONY: all lint test fuzz demo tool dist check clean
