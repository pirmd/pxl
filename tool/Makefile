TOOL = bdf2pxl
TOOL_TST = test_bdf2pxl

PXL_DIR = ${.CURDIR:H}

-include $(PXL_DIR)/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
CFLAGS += -std=c99 -Wall -Wextra

# Sanitizer flags for these standalone tools
CFLAGS_SAN ?=
CFLAGS += $(CFLAGS_SAN)

# OpenBSD malloc(3) hardening for test runs (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

# Lint flags for these standalone tool
CFLAGS_LINT ?= -Wall -Wextra -Wpedantic -Wshadow -Wvla -Wwrite-strings \
	-Wold-style-definition -Wconversion
CFLAGS_LINT += $(CFLAGS_LINT_LOCAL)

all: $(TOOL)

.for d in $(TOOL)
$(d): $(d).c
	$(CC) $(CFLAGS) $(d).c -o $@ $(LDFLAGS)
.endfor


test: $(TOOL) $(TOOL_TST)
	@for t in $(TOOL_TST); do \
		MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$${t} >/dev/null || { echo "$${t} FAIL"; exit 1; }; \
		done

.for t in $(TOOL_TST)
$(t): $(TOOL) $(t).c
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(TOOL:%=%.c) $(TOOL_TST:%=%.c)

clean:
	rm -f $(TOOL) $(TOOL_TST)

.PHONY: all clean test lint
