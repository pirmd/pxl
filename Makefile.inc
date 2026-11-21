# Requires bmake (NetBSD make).
# Shared defaults read by each Makefile of pxl repo modules.

PXL_DIR ?= ${.CURDIR}
.include "$(PXL_DIR)/pxl.mk"


# Lint flags for every module
CFLAGS_LINT ?= -Wall -Wextra -Wpedantic -Wshadow -Wvla -Wwrite-strings \
	-Wold-style-definition -Wconversion
# Developer-local extras lint flags
CFLAGS_LINT += $(CFLAGS_LINT_LOCAL)

# Sanitizer flags, appended to CFLAGS.
CFLAGS_SAN ?=

# Compiler and default flags
CC     ?= cc
CFLAGS ?= -O0 -g

# Mandatory flags
CFLAGS += -std=c99 -Wall -Wextra
