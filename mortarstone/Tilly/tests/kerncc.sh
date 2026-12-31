#!/bin/sh
# End-to-end test of the actual KernCC -> KernIR -> KrnIDL -> DynLOAD pipeline.
set -eu
tilly=$1
millstone=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/catalog" "$tmp/catalog/kernels" "$tmp/work"
export TMPDIR="$tmp/work"
export TILLY_KERNCC_CATALOG="$tmp/catalog"
export TILLY_ALLOW_NATIVE_KERNELS=1
unset TILLY_KERNIR_LIBRARIES
cat >"$tmp/catalog/MANIFEST.yaml" <<'YAML'
modules:
- name: dependency
  header: kernels/dependency.h
  implementation: static-inline
  dependencies: []
- name: mixed-types
  header: kernels/mixed.h
  implementation: static-inline
  dependencies: [dependency]
- name: unsupported
  header: kernels/unsupported.h
  implementation: static-inline
  dependencies: []
YAML
cat >"$tmp/catalog/kernels/dependency.h" <<'C'
#ifndef TEST_DEP_H
#define TEST_DEP_H
static inline int bias(void) { return 7; }
#endif
C
cat >"$tmp/catalog/kernels/mixed.h" <<'C'
#include "dependency.h"
static int counter;
static inline int add(int a, int b) { return a + b; }
static inline int tick(void) { return ++counter; }
static inline signed char narrow(signed char x) { return x; }
static inline unsigned short small(unsigned short x) { return x; }
static inline long long mixed(int a, unsigned int b, short c, unsigned char d, long e, unsigned long f, long long g, unsigned long long h) {
    return (long long)a + b + c + d + e + (long long)f + g + (long long)h + bias();
}
static inline unsigned long long huge(void) { return 9223372036854775808ULL; }
static inline void reset(void) { counter = 0; }
static inline int boolean(_Bool x) { return x ? 1 : 0; }
static inline int* pointer(int* p) { return p; }
C
printf '%s\n' 'static inline int* pointer(int* p) { return p; }' >"$tmp/catalog/kernels/unsupported.h"
program() {
    cat >"$tmp/program.tly" <<'TLY'
G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "KernCC integration test"
};
TLY
    printf '%s\n' "$@" >>"$tmp/program.tly"
}
reject() {
    pattern=$1; shift
    if "$@" >"$tmp/out" 2>"$tmp/err"; then
        echo "unexpected success: $*" >&2; exit 1
    fi
    grep -Ei "$pattern" "$tmp/err" >/dev/null || { cat "$tmp/err" >&2; exit 1; }
}
clean() { [ -z "$(ls -A "$TMPDIR")" ]; }
import='G:ImportKernel(K){kernels.millstone.mixed-types};'
program "$import" 'G:ImportKernel(Alias){kernels.millstone.mixed-types};' \
    'K:add{19,23};' 'K:tick{};' 'Alias:tick{};' 'K:narrow{-15};' 'K:small{65535};' \
    'K:mixed{-1,2,-3,4,5,6,7,8};' 'K:boolean{1};' 'K:reset{};' 'Alias:tick{};'
TILLY_KERNIR_CC=/nonexistent TILLY_KERNIR_NEOTMG=/nonexistent "$tilly" check "$tmp/program.tly" >"$tmp/out"
grep -x OK "$tmp/out"
TILLY_KERNIR_CC=/nonexistent TILLY_KERNIR_NEOTMG=/nonexistent "$tilly" inspect "$tmp/program.tly" >"$tmp/out"
clean
"$tilly" run "$tmp/program.tly" >"$tmp/out"
# A nil (void) top-level result is not printed by the Tilly engine.
printf '%s\n' 42 1 2 -15 65535 35 1 1 >"$tmp/expected"
cmp "$tmp/expected" "$tmp/out"
clean
reject 'TILLY_ALLOW_NATIVE_KERNELS' env TILLY_ALLOW_NATIVE_KERNELS=0 "$tilly" check "$tmp/program.tly"
reject 'backend executable failed|nonexistent' env TILLY_KERNIR_CC=/nonexistent "$tilly" run "$tmp/program.tly"
clean
for code in 'K:narrow{128};' 'K:small{-1};' 'K:huge{};'; do
    program "$import" "$code"
    reject 'integer range' "$tilly" run "$tmp/program.tly"
    clean
done
program "$import" 'K:boolean{2};'
reject 'boolean' "$tilly" run "$tmp/program.tly"
program "$import" 'K:add{1};'
reject 'argument count' "$tilly" check "$tmp/program.tly"
program "$import" 'K:pointer{0};'
reject 'unknown form|not exported' "$tilly" check "$tmp/program.tly"
program "$import" "$import"
reject 'duplicate' "$tilly" check "$tmp/program.tly"
program 'G:ImportKernel(K){kernels.millstone.unsupported};'
reject 'no supported integer exports' "$tilly" check "$tmp/program.tly"
program 'G:ImportKernel(K){kernels.millstone.absent};'
reject 'unknown kernel' "$tilly" check "$tmp/program.tly"
program 'G:ImportKernel(K){kernels.mulib.popcount};'
reject 'kernels.millstone' "$tilly" check "$tmp/program.tly"
program 'Expr:Eval{6 * 7};'
env TILLY_ALLOW_NATIVE_KERNELS=0 TILLY_KERNCC_CATALOG=/nonexistent "$tilly" run "$tmp/program.tly" >"$tmp/out"
grep -x 42 "$tmp/out"
# Actual repository manifest, implementation macro and system-header handling.
program 'G:ImportKernel(Bits){kernels.millstone.popcount};' 'Bits:mulib_popcount_u64{255};' 'Bits:mulib_popcount_ctz{8};'
TILLY_KERNCC_CATALOG="$millstone" "$tilly" run "$tmp/program.tly" >"$tmp/out"
printf '%s\n' 8 3 >"$tmp/expected"
cmp "$tmp/expected" "$tmp/out"
clean
echo 'Tilly KernCC integration passed'
