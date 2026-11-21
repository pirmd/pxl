TOOL = bdf2pxl
TOOL_TST = test_bdf2pxl

-include ${.CURDIR:H}/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk.
# POSIX prototypes (getopt, strdup, popen, mkstemp) are requested per-file
# via _POSIX_C_SOURCE at the top of each .c, keeping flags pure -std=c99.
CFLAGS += -std=c99 -Wall -Wextra

# Sanitizer flags, local copy (tool/ does not include Makefile.inc), same
# contract as the rest of the repo. Empty by default; see config.mk.example.
CFLAGS_SAN ?=
CFLAGS += $(CFLAGS_SAN)

# OpenBSD malloc(3) hardening for test runs (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

# Lint flags for this standalone tool (kept local: tool/ does not include
# Makefile.inc): same pattern as Makefile.inc -- default set replaceable
# wholesale from config.mk (?=), local extras append via CFLAGS_LINT_LOCAL.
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

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(TOOL:%=%.c) $(TOOL_TST:%=%.c)

.for t in $(TOOL_TST)
$(t): $(TOOL) $(t).c
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

clean:
	rm -f $(TOOL) $(TOOL_TST)

.PHONY: all clean test lint
