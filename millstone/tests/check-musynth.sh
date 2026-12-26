#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT HUP INT TERM
cc=${CC:-cc}
cxx=${CXX:-c++}
flags="-std=c11 -Wall -Wextra -Wpedantic -Werror"
"$cc" $flags -Ikernels tests/test-musynth-kernels.c -lm -o "$temp/regressions"
"$temp/regressions"
"$cc" $flags -Ikernels tests/musynth-spsc-thread.c -pthread -o "$temp/spsc"
"$temp/spsc"
if [ "$(uname -s)" = Linux ]; then
    "$cc" $flags -Ikernels tests/musynth-ipc-process.c -o "$temp/ipc"
    "$temp/ipc"
fi
# Only include newly documented audio module paths, not unrelated legacy headers.
sed -n 's/^#include "\(mulib-.*\.h\)"/\1/p' tests/test-musynth-kernels.c |
while IFS= read -r header; do
    case "$header" in mulib-audio.h|mulib-midi.h) continue;; esac
    printf '#include "%s"\n' "$header" | "$cc" $flags -Ikernels -x c -fsyntax-only -
    printf '#include "%s"\n' "$header" | "$cxx" -std=c++17 -Wall -Wextra -Wpedantic -Werror -Ikernels -x c++ -fsyntax-only -
done
