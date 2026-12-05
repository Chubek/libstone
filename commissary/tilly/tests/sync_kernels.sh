#!/bin/sh
# Standalone test for scripts/sync_kernels.pl.
#
# It builds a fake repository tree with a handful of millstone kernel headers,
# then drives the sync script through its modes and asserts the outcomes.
set -eu
script=${1:-scripts/sync_kernels.pl}
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT

ms="$root/millstone/kernels"
tilly="$root/commissary/tilly"
mkdir -p "$ms" "$tilly/kernels" "$tilly/src"

header() {
    name=$1
    impl=$2
    cat > "$ms/mulib-$name.h" <<EOF
#ifndef MULIB_${impl}_H
#define MULIB_${impl}_H
int mulib_${name}_run(const char *text);
#endif
#if defined(MULIB_IMPL_${impl}) && !defined(MULIB_${impl}_IMPLEMENTED)
#define MULIB_${impl}_IMPLEMENTED
int mulib_${name}_run(const char *text) { return 1; }
#endif
EOF
}

header alpha ALPHA
header beta  BETA

# Pretend alpha is bound into the shim; beta is only available.
cat > "$tilly/src/kernel_bind.c" <<'EOF'
#define MULIB_IMPL_ALPHA
#include "mulib-alpha.h"
EOF
: > "$tilly/src/kernel_manifest.c"

run() { perl "$script" --root "$root" --millstone "$ms" --tilly "$tilly" "$@"; }
expect_fail() {
    if run "$@" >/dev/null 2>&1; then
        echo "expected failure: $*" >&2
        exit 1
    fi
}
expect_ok() {
    if ! run "$@" >/dev/null 2>&1; then
        echo "expected success: $*" >&2
        exit 1
    fi
}

# 1. A fresh tree is out of date until synced.
expect_fail --check
# 2. Sync adds every discovered kernel.
expect_ok --sync
# 3. The tree is now current and stays deterministically current.
expect_ok --check
expect_ok --sync
expect_ok --check

python3 -c '
import json, sys
with open(sys.argv[1]) as f:
    d = json.load(f)
assert d["schema"] == 1
assert d["kernel_count"] == 2, d["kernel_count"]
assert d["bound_count"] == 1, d["bound_count"]
by_header = {k["header"]: k for k in d["kernels"]}
assert by_header["mulib-alpha.h"]["state"] == "bound"
assert by_header["mulib-beta.h"]["state"] == "available"
assert by_header["mulib-alpha.h"]["impl"] == ["MULIB_IMPL_ALPHA"]
assert "mulib_alpha_run" in by_header["mulib-alpha.h"]["functions"]
assert by_header["mulib-beta.h"]["symbol"] == "kernel.beta"
' "$tilly/kernels/registry.json"

grep -q 'kernel.alpha' "$tilly/src/kernel_inventory.h"
grep -q 'kernel.beta'  "$tilly/src/kernel_inventory.h"

# 4. A newly added upstream kernel is detected and then added to Tilly.
header gamma GAMMA
if run --check > "$root/check.log" 2>&1; then
    echo "expected --check to detect the new gamma kernel" >&2
    exit 1
fi
grep -q 'mulib-gamma.h' "$root/check.log"
expect_ok --sync
expect_ok --check
python3 -c '
import json, sys
with open(sys.argv[1]) as f:
    d = json.load(f)
assert d["kernel_count"] == 3
assert any(k["header"] == "mulib-gamma.h" and k["state"] == "available"
           for k in d["kernels"])
' "$tilly/kernels/registry.json"

# 5. --json is read-only and valid.
run --json | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["kernel_count"] == 3'

# 6. A removed upstream kernel is detected and dropped from the inventory.
rm -f "$ms/mulib-gamma.h"
expect_fail --check
expect_ok --sync
expect_ok --check
python3 -c '
import json, sys
with open(sys.argv[1]) as f:
    d = json.load(f)
assert d["kernel_count"] == 2
' "$tilly/kernels/registry.json"

# 7. A bound kernel that disappears upstream is a hard error.
rm -f "$ms/mulib-alpha.h"
expect_fail --sync
if run --check > "$root/bound.log" 2>&1; then
    echo "expected --check to reject a vanished bound kernel" >&2
    exit 1
fi
grep -q 'missing upstream' "$root/bound.log"

echo "sync_kernels tests passed"
