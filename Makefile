# pxl - Minimal 2D Graphics Library

LIB = libpxl.a

-include config.mk
.include "Makefile.inc"
SRC    = $(PXL_NOBACKEND_SRC) $(PXL_BACKEND_SRC)
CFLAGS += $(PXL_CFLAGS)
CFLAGS += $(CFLAGS_SAN)

# Display backends whose live test runs in `make check` (default: x11 sdl).
# Drop one your environment lacks, e.g.: make check PXL_CHECK_BACKENDS=x11
PXL_CHECK_BACKENDS ?= x11 sdl

all: $(LIB)

OBJ = ${SRC:.c=.o}

$(LIB): $(OBJ)
	rm -f $@
	ar rcs $@ $(OBJ)

${OBJ}: $(PXL_HDR)

lint: lint-backend
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(PXL_NOBACKEND_SRC) $(PXL_HDR)
	$(MAKE) -C test lint
	$(MAKE) -C fuzz lint
	$(MAKE) -C demo lint
	$(MAKE) -C tool lint

lint-backend:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(PXL_BACKEND_SRC)

test: $(LIB)
	$(MAKE) -C test test

fuzz: $(LIB)
	$(MAKE) -C fuzz fuzz

check:
	@$(MAKE) PXL_BACKEND=null clean lint test fuzz demo
	@$(MAKE) -C tool test
.for be in $(PXL_CHECK_BACKENDS)
	@$(MAKE) PXL_BACKEND=$(be) clean lint-backend
	@$(MAKE) -C test PXL_BACKEND=$(be) test_backend
.endfor

demo: $(LIB)
	$(MAKE) -C demo

tool:
	$(MAKE) -C tool

# Vendoring snapshot: source tarball to drop into a consumer's vendor/pxl
# (see README "Vendoring"). One backend only, per PXL_BACKEND.
GIT_COMMIT != git rev-parse --short HEAD 2>/dev/null || echo dev
DIST        = pxl-$(GIT_COMMIT)-$(PXL_BACKEND)
DIST_FILES  = LICENSE README Makefile Makefile.inc pxl.mk config.mk.example $(SRC) $(PXL_HDR)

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

.PHONY: all lint lint-backend test fuzz demo tool dist check clean
