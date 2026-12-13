#!/bin/sh
# Compile only: uses installed x86 glibc headers and Linux UAPI with a local
# empty stubs-32.h shim. The freestanding binaries link libgcc, not libc.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
scratch=${TMPDIR:-/tmp}
if [ -z "${TMPDIR:-}" ] && [ -d /tmp/opencode ]; then
    scratch=/tmp/opencode
fi
tmp=$(mktemp -d "$scratch/evdev-i386.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT HUP INT TERM
mkdir "$tmp/gnu"
: > "$tmp/gnu/stubs-32.h"
for mode in time32 time64; do
    case $mode in
        time32) flags= ;;
        time64) flags='-D_TIME_BITS=64 -D_FILE_OFFSET_BITS=64' ;;
    esac
    # Intentional word splitting for the two optional -D arguments.
    ${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Wpedantic -Werror -D_GNU_SOURCE $flags -I "$tmp" \
        -I "$root/millstone/kernels" -c \
        "$root/millstone/tests/evdev-wire-integration.c" -o "$tmp/$mode.o"
    printf '%s\n' "i386 $mode compile: PASS"
    ${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Wpedantic -Werror -D_GNU_SOURCE $flags -I "$tmp" \
        -I "$root/millstone/kernels" -ffunction-sections -fdata-sections \
        -fno-stack-protector -fno-pie -fno-builtin -nostdlib -no-pie \
        -Wl,--gc-sections "$root/millstone/tests/evdev-wire-i386-runtime.c" \
        -lgcc -o "$tmp/$mode"
    "$tmp/$mode"
    printf '%s\n' "i386 $mode freestanding runtime: PASS"
done
