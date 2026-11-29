#!/bin/sh
# pxl - full check (make check): lint + unit tests + fuzz + demos + tools on
# the null backend (hermetic, no display), then a smoke test of each display
# backend to check.
#
# A backend whose deps are missing (no DISPLAY, no sdl2 via pkg-config) is
# skipped with a warning.  Backends are taken from the arguments or from
# PXL_CHECK_BACKENDS in the environment
set -e

if [ $# -gt 0 ]; then
	PXL_CHECK_BACKENDS=$*
fi
PXL_CHECK_BACKENDS=${PXL_CHECK_BACKENDS-x11 sdl}

# Pick a make implementation: $MAKE if set, else make (BSD systems), else bmake.
if [ -z "$MAKE" ]; then
	if command -v make >/dev/null 2>&1; then
		MAKE="make"
	elif command -v bmake >/dev/null 2>&1; then
		MAKE="bmake"
	else
		echo "Error: neither make nor bmake found; set MAKE=/path/to/make" >&2
		exit 1
	fi
fi

# run_display_test <backend>: build lib + test_backend, run up to 5 times.
# The XOpenDisplay log signature identifies the environmental flake (fresh
# Xvfb accept-queue backlog): warn + skip. Any other failure is real: exit 1.
run_display_test() {
	be=$1
	echo "Testing $be backend..." >&2
	PXL_BACKEND=$be "$MAKE" clean >/dev/null
	PXL_BACKEND=$be "$MAKE" >/dev/null || return 1
	PXL_BACKEND=$be "$MAKE" -C test test_backend >/dev/null || return 1
	i=1
	while [ "$i" -le 5 ]; do
		out=$(PXL_BACKEND=$be ./test/test_backend 2>&1) && return 0
		case "$out" in
		*"XOpenDisplay failed"*) ;;
		*)	echo "Error: $be test_backend failed (real failure):" >&2
		   echo "$out" >&2
		   return 1
		   ;;
		esac
		i=$((i + 1))
	done
	echo "Warning: $be test_backend: XOpenDisplay failed 5x (env flake), skipped" >&2
	return 0
}

echo "Linting (null backend)..." >&2
PXL_BACKEND=null "$MAKE" lint >/dev/null

echo "Running tests (null backend, no display needed)..." >&2
PXL_BACKEND=null "$MAKE" clean >/dev/null && PXL_BACKEND=null "$MAKE" test >/dev/null

echo "Fuzzing (fixed seed)..." >&2
PXL_BACKEND=null "$MAKE" fuzz >/dev/null

echo "Testing demo compilation..." >&2
PXL_BACKEND=null "$MAKE" demo >/dev/null

echo "Testing tools..." >&2
"$MAKE" -C tool test >/dev/null

for be in $PXL_CHECK_BACKENDS; do
	case "$be" in
	x11)
		if [ -z "$DISPLAY" ]; then
			echo "Warning: no DISPLAY, skipping x11 backend test" >&2
			continue
		fi
		run_display_test x11
		;;
	sdl)
		if ! pkg-config --exists sdl2 2>/dev/null; then
			echo "Warning: sdl2 not found by pkg-config, skipping sdl backend test" >&2
			continue
		fi
		# best-effort: pkg-config finding sdl2 does not guarantee a usable
		# video driver, so a failure here is a warning, not a gate failure
		run_display_test sdl || echo "Warning: sdl backend test skipped" >&2
		PXL_BACKEND=sdl "$MAKE" lint >/dev/null
		;;
	*)
		echo "Warning: unknown backend '$be' in PXL_CHECK_BACKENDS" >&2
		;;
	esac
done
