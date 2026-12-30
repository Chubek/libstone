#!/bin/sh
# Validate the actual BEKERN-produced ET_REL object through an independent linker.
set -eu
if [ "$#" -ne 1 ]; then echo "usage: $0 native-test-executable" >&2; exit 2; fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"$1" "$work/out.o"
cat > "$work/caller.c" <<'C'
#include <stdint.h>
extern int64_t lazuli_entry(void);
int main(void) { return lazuli_entry() == 42 ? 0 : 1; }
C
${CC:-cc} -std=c11 -Wl,-z,noexecstack "$work/caller.c" "$work/out.o" -o "$work/caller"
"$work/caller"
