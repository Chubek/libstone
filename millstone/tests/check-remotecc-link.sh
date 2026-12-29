#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cc=${CC:-cc}
cxx=${CXX:-c++}
build=$(mktemp -d "${TMPDIR:-/tmp}/mulib-remotecc-link.XXXXXX")
trap 'rm -rf "$build"' EXIT HUP INT TERM
for name in sha cryptohash sandbox-profile ipc-framed actioncache compilercmd contentstore joblease lan-discovery net-backoff net-cidr net-heartbeat net-replay-window net-rtt net-udp remotebuild remoteexec resourcebudget toolchainfingerprint treesync workerpool worksteal; do
    macro=$(printf '%s' "$name" | tr '[:lower:]-' '[:upper:]_')
    printf '#define MULIB_IMPL_%s\n#include "mulib-%s.h"\n' "$macro" "$name" > "$build/$name.c"
    "$cc" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Werror -I"$root/kernels" -c "$build/$name.c" -o "$build/$name.o"
done
"$cxx" -std=c++17 -Wall -Wextra -Wpedantic -Werror -I"$root/kernels" "$root/tests/remotecc-link.cpp" "$build"/*.o -pthread -lm -o "$build/consumer"
"$build/consumer"
