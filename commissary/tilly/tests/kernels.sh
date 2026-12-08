#!/bin/sh
# Runtime C kernel import tests.  The test needs a Cephyr executable, a host C
# compiler, and (on this platform) support for loading shared objects.  It is
# opt-in: `make test-kernels` or the `tilly_kernels` CTest.
set -eu
tilly=$1
cephyr=$2
# Several cases run from a different working directory, so make the tool paths
# independent of the caller's cwd.
case "$tilly" in /*) ;; *) tilly=$PWD/$tilly ;; esac
case "$cephyr" in /*) ;; *) cephyr=$PWD/$cephyr ;; esac
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export TILLY_CEPHYR="$cephyr" TILLY_ALLOW_NATIVE_KERNELS=1
unset TILLY_KERNEL_CC TILLY_KERNEL_TIMEOUT
cc=${CC:-cc}
ar=${AR:-ar}
here=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
millstone="$here/../../../millstone/kernels"
root="$tmp/first kernels"
other="$tmp/second"
mkdir -p "$root/demo/nested" "$root/support" "$root/extra" "$other" "$tmp/library"
export TILLY_KERNEL_PATH="$root:$other:$millstone"
cat >"$root/.tilly" <<'LUA'
local api = "widget_"
return {
  version = 1, namespace = "vendor",
  prefix = "pack-", suffix = ".inc", underscores_to_hyphens = true,
  implementation_prefix = "PACK_IMPL_", library_root = "../library",
  include_dirs = { "support" }, defines = { "BIAS=2" }, export_prefix = api,
  overrides = {
    alternative = {
      header = "odd-file.h", companions = { "operations.c" }, implementation = false,
      defines = { "BIAS=10" }, link_declarations = true, inline = "skip",
    },
    external = { inline = "extern" },
    umbrella = { export_from = { "support/local_config.h" } },
    shared = { companions = { "libtilly_test.so" }, link_declarations = true },
    dedup = {
      companions = { "twice.c" }, link_declarations = true,
      export_from = { "support/dup_a.h", "support/dup_b.h" },
    },
    counter = {
      companions = { "libcounter.a" }, implementation = false,
      link_declarations = true,
    },
    mathlink = { companions = { "mroot.c" }, link = { "m" }, link_declarations = true },
    extra = { include_dirs = { "extra" } },
    staticextern = { inline = "extern" },
    missing = { companions = { "absent.c" }, implementation = false },
    textonly = {},
  },
}
LUA
printf '%s\n' 'return { version = 1, namespace = "vendor" }' >"$other/.tilly"
cat >"$root/support/local_config.h" <<'C'
#define LOCAL_BIAS 3
static inline int widget_hidden(int x) { return x; }
C
cat >"$root/support/dup_a.h" <<'C'
int widget_twice(int x);
C
cat >"$root/support/dup_b.h" <<'C'
/* The same declaration through a second export path. */
int widget_twice(int x);
C
cat >"$root/extra/extra_config.h" <<'C'
#define EXTRA_BIAS 10
C
cat >"$root/demo/pack-ops-set.inc" <<'C'
#include <stdint.h>
#include <local_config.h>
#ifndef PACK_IMPL_OPS_SET
#error implementation macro was not defined
#endif
static inline int widget_difference(int a, int b) { return a - b; }
static inline unsigned widget_narrow(unsigned char a) { return a; }
static inline uint64_t widget_too_large(void) { return UINT64_MAX; }
static inline void widget_nop(void) {}
static inline const char *widget_unsupported(const char *s) { return s; }
static inline int leaked(int a) { return a; }
static inline int widget_char_bump(char c) { return c + 1; }
static inline char widget_char_echo(char c) { return c; }
static inline signed char widget_signed_echo(signed char c) { return c; }
static inline unsigned char widget_unsigned_echo(unsigned char c) { return c; }
static inline _Bool widget_even(int x) { return (x % 2) == 0; }
static inline int widget_bool_arg(_Bool b) { return b ? 7 : 9; }
static inline int widget_eight(int a, int b, int c, int d,
                               int e, int f, int g, int h)
{
    return a + b + c + d + e + f + g + h;
}
/* Nine arguments exceed the bridge limit, so this export is skipped. */
static inline int widget_nine(int a, int b, int c, int d, int e,
                              int f, int g, int h, int i)
{
    return a + b + c + d + e + f + g + h + i;
}
int widget_bias(void) { return BIAS + LOCAL_BIAS; }
extern int widget_declaration_only(int x);
C
cat >"$root/demo/nested/pack-deep.inc" <<'C'
static inline int widget_deep(int x) { return x * 10; }
C
cat >"$root/pack-dedup.inc" <<'C'
#include "dup_a.h"
#include "dup_b.h"
C
cat >"$root/pack-counter.inc" <<'C'
int widget_counter(int x);
C
cat >"$root/pack-mathlink.inc" <<'C'
int widget_root(int x);
C
cat >"$root/pack-extra.inc" <<'C'
#include <extra_config.h>
static inline int widget_extra(int x) { return x + EXTRA_BIAS; }
C
cat >"$root/pack-missing.inc" <<'C'
extern int widget_absent(int x);
C
cat >"$root/pack-textonly.inc" <<'C'
static inline const char *widget_word(void) { return "text"; }
C
cat >"$root/pack-staticextern.inc" <<'C'
/* A static inline definition remains local; a plain inline definition is
   materialized by the adapter in "extern" mode. */
static inline int widget_static_kept(int x) { return x + 1; }
inline int widget_static_extern(int x) { return x + 2; }
C
cat >"$root/pack-enumdemo.inc" <<'C'
/* Named enumerations use their underlying integer representation but keep
   the enum type in the generated signature. */
enum widget_color { WIDGET_RED, WIDGET_GREEN = 5 };
static inline enum widget_color widget_next_color(enum widget_color c)
{
    return c == WIDGET_GREEN ? WIDGET_RED : WIDGET_GREEN;
}
C
mkdir -p "$other/demo"
printf '%s\n' 'static inline int widget_difference(int a, int b) { return 100; }' >"$other/demo/ops_set.h"
printf '%s\n' 'static inline int value(void) { return 17; }' >"$other/fallthrough.h"
cat >"$root/odd-file.h" <<'C'
#ifdef PACK_IMPL_ODD_FILE
#error explicitly disabled implementation macro was defined
#endif
int widget_offset(void) { return BIAS; }
static inline int widget_skipped(void) { return -1; }
extern int widget_companion(int x);
C
cat >"$tmp/library/operations.c" <<'C'
#ifdef PACK_IMPL_ODD_FILE
#error the implementation macro leaked into a companion translation unit
#endif
int widget_companion(int x) { return x * 2; }
C
cat >"$tmp/library/twice.c" <<'C'
int widget_twice(int x) { return x * 2; }
C
cat >"$tmp/library/counter.c" <<'C'
int widget_counter(int x) { return x + 1000; }
C
"$cc" -fPIC -c "$tmp/library/counter.c" -o "$tmp/counter.o"
"$ar" rcs "$tmp/library/libcounter.a" "$tmp/counter.o"
cat >"$tmp/library/mroot.c" <<'C'
#include <math.h>
int widget_root(int x) { return (int)sqrt((double)x); }
C
printf '%s\n' '#include <local_config.h>' >"$root/pack-umbrella.inc"
cat >"$root/pack-external.inc" <<'C'
inline int widget_external(int x) { return x + 1; }
C
printf '%s\n' 'int widget_shared(int x);' >"$root/pack-shared.inc"
printf '%s\n' 'int widget_shared(int x) { return x * 3; }' >"$tmp/shared.c"
"$cc" -fPIC -shared -Wl,-soname,libtilly_test.so "$tmp/shared.c" -o "$tmp/library/libtilly_test.so"
# A symlink that stays inside the header root is a valid header.
printf '%s\n' 'static inline int widget_inner(void) { return 77; }' >"$root/demo/pack-inner-target.inc"
ln -s "$root/demo/pack-inner-target.inc" "$root/pack-inner.inc"
cat >"$tmp/preamble" <<'TLY'
G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "Kernel smoke test"
};
TLY
program() {
    cat "$tmp/preamble" >"$tmp/input.tly"
    printf '%s\n' "$@" >>"$tmp/input.tly"
}
reject() {
    expected=$1; shift
    if "$@" >"$tmp/out" 2>"$tmp/err"; then
        echo "kernel command unexpectedly succeeded: $*" >&2
        exit 1
    fi
    if ! grep -F "$expected" "$tmp/err" >/dev/null; then
        echo "missing expected diagnostic: $expected" >&2
        cat "$tmp/err" >&2
        exit 1
    fi
}
# A few diagnostics (timeouts, duplicate signatures) are allowed to be
# worded differently; match those case-insensitively on stable words.
reject_case() {
    pattern=$1; shift
    if "$@" >"$tmp/out" 2>"$tmp/err"; then
        echo "kernel command unexpectedly succeeded: $*" >&2
        exit 1
    fi
    if ! grep -E -i -q "$pattern" "$tmp/err"; then
        echo "missing expected diagnostic (/$pattern/): $*" >&2
        cat "$tmp/err" >&2
        exit 1
    fi
}
expect_line() {
    if ! grep -xF "$1" "$tmp/out" >/dev/null; then
        echo "missing expected output line: $1" >&2
        cat "$tmp/out" >&2
        exit 1
    fi
}
expect_text() {
    if ! grep -F "$1" "$tmp/out" >/dev/null; then
        echo "missing expected output text: $1" >&2
        cat "$tmp/out" >&2
        exit 1
    fi
}
local_import='G:ImportKernel(KFoo){kernels.vendor.demo.ops_set};'
program "$local_import" 'G:ImportKernel(KBits){kernels.mulib.popcount};' \
   'KFoo:widget_difference{3,8};' 'KFoo:widget_difference{Expr:Eval{12}; Expr:Eval{5};};' \
   'KBits:mulib_popcount_u64{255};' 'KFoo:widget_nop{};' 'KFoo:widget_bias{};' \
   'G:ImportKernel(KAlt){kernels.vendor.alternative};' 'KAlt:widget_companion{21};' 'KAlt:widget_offset{};' \
   'G:ImportKernel(KExt){kernels.vendor.external};' 'KExt:widget_external{41};' \
   'G:ImportKernel(KFall){kernels.vendor.fallthrough};' 'KFall:value{};' \
   'G:ImportKernel(KShared){kernels.vendor.shared};' 'KShared:widget_shared{14};' \
   'G:ImportKernel(KUmbrella){kernels.vendor.umbrella};' 'KUmbrella:widget_hidden{11};' \
   'G:ImportKernel(KDeep){kernels.vendor.demo.nested.deep};' 'KDeep:widget_deep{5};' \
   'G:ImportKernel(KDup){kernels.vendor.dedup};' 'KDup:widget_twice{21};' \
   'G:ImportKernel(KCounter){kernels.vendor.counter};' 'KCounter:widget_counter{1};' \
   'G:ImportKernel(KMath){kernels.vendor.mathlink};' 'KMath:widget_root{49};' \
   'G:ImportKernel(KInner){kernels.vendor.inner};' 'KInner:widget_inner{};' \
   'G:ImportKernel(KExtra){kernels.vendor.extra};' 'KExtra:widget_extra{5};' \
   'G:ImportKernel(KStaticExtern){kernels.vendor.staticextern};' \
   'KStaticExtern:widget_static_kept{1};' 'KStaticExtern:widget_static_extern{1};' \
   'G:ImportKernel(KEnum){kernels.vendor.enumdemo};' \
   'KEnum:widget_next_color{0};' 'KEnum:widget_next_color{5};' \
   'KFoo:widget_char_bump{64};' 'KFoo:widget_char_echo{-5};' \
   'KFoo:widget_signed_echo{-100};' 'KFoo:widget_unsigned_echo{200};' \
   'KFoo:widget_even{4};' 'KFoo:widget_bool_arg{1};' 'KFoo:widget_bool_arg{0};' \
   'KFoo:widget_eight{1,2,3,4,5,6,7,8};'
# Checking projects the interface but must not run the native compiler.
env TILLY_KERNEL_CC=/definitely/not-a-compiler "$tilly" check "$tmp/input.tly" >"$tmp/out"
expect_line OK
# Inspecting prints the program projection and does not compile or load the
# generated bridge either.
env TILLY_KERNEL_CC=/definitely/not-a-compiler "$tilly" inspect "$tmp/input.tly" >"$tmp/out"
expect_text 'Kernel smoke test'
"$tilly" run "$tmp/input.tly" >"$tmp/out"
printf '%s\n' -5 7 8 5 42 10 42 17 42 11 \
    50 42 1001 7 77 15 2 3 5 0 65 -5 -100 200 1 7 9 36 >"$tmp/want"
if ! cmp "$tmp/out" "$tmp/want" >/dev/null; then
    echo "kernel run output differs (expected, then actual):" >&2
    diff "$tmp/want" "$tmp/out" >&2 || true
    exit 1
fi
reject_case 'TILLY_ALLOW_NATIVE_KERNELS' env TILLY_ALLOW_NATIVE_KERNELS=0 "$tilly" run "$tmp/input.tly"
# check still executes the trusted projection path, so it needs the same flag.
reject_case 'TILLY_ALLOW_NATIVE_KERNELS' env TILLY_ALLOW_NATIVE_KERNELS=0 "$tilly" check "$tmp/input.tly"
reject_case 'not-a-compiler|KERNEL_CC' env TILLY_KERNEL_CC=/definitely/not-a-compiler "$tilly" run "$tmp/input.tly"

# Character types follow the target ABI (char is signed on x86-64) and the
# bridge range-checks narrowing conversions.
program "$local_import" 'KFoo:widget_narrow{256};'
reject 'out of range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_unsigned_echo{256};'
reject 'out of range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_unsigned_echo{-1};'
reject 'out of range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_signed_echo{128};'
reject 'out of range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_char_echo{200};'
reject 'out of range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_bool_arg{2};'
reject 'out of range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_too_large{};'
reject 'exceeds Tilly integer range' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_difference{4};'
reject 'argument count mismatch' "$tilly" check "$tmp/input.tly"
program "$local_import" 'KFoo:widget_eight{1,2,3,4,5,6,7,8,9};'
reject 'argument count mismatch' "$tilly" check "$tmp/input.tly"
program "$local_import" 'KFoo:widget_difference{Expr:Eval{1.5}; Expr:Eval{2};};'
reject 'kernel expects integer arguments' "$tilly" run "$tmp/input.tly"
program "$local_import" 'KFoo:widget_unsupported{4};'
reject 'unknown form' "$tilly" check "$tmp/input.tly"
program "$local_import" 'KFoo:widget_declaration_only{4};'
reject 'unknown form' "$tilly" check "$tmp/input.tly"
program "$local_import" 'KFoo:widget_nine{1,2,3,4,5,6,7,8,9};'
reject 'unknown form' "$tilly" check "$tmp/input.tly"
program "$local_import" "$local_import"
reject_case 'duplicate' "$tilly" check "$tmp/input.tly"
program 'G:ImportKernel(KOther){example.math};'
reject_case 'kernel' "$tilly" check "$tmp/input.tly"
program "$local_import" 'KFoo:widget_hidden{4};'
reject 'unknown form' "$tilly" check "$tmp/input.tly"
program "$local_import" 'KFoo:leaked{4};'
reject 'unknown form' "$tilly" check "$tmp/input.tly"
program 'G:ImportKernel(KAlt){kernels.vendor.alternative};' 'KAlt:widget_skipped{};'
reject 'unknown form' "$tilly" check "$tmp/input.tly"
program 'G:ImportKernel(KText){kernels.vendor.textonly};'
reject_case 'no supported|not supported|no usable|no callable' "$tilly" check "$tmp/input.tly"

# Kernel imports are a Program feature.  A Module file must reject them even
# when the header itself resolves.
cat >"$tmp/module.tly" <<'TLY'
G:Declare(Module){example.module};
G:ImportKernel(KFoo){kernels.vendor.demo.ops_set};
TLY
reject_case 'program' env TILLY_KERNEL_PATH="$root:$other:$millstone" "$tilly" check "$tmp/module.tly"

# An identically-declared export reachable through two headers is one kernel.
# A genuinely conflicting redeclaration is rejected by the C frontend first.
program 'G:ImportKernel(KDup){kernels.vendor.dedup};' 'KDup:widget_twice{6};'
"$tilly" run "$tmp/input.tly" >"$tmp/out"
expect_line 12
printf '%s\n' 'int widget_twice(int x);' 'long widget_twice(long x);' >"$root/support/dup_b.h"
program 'G:ImportKernel(KDup){kernels.vendor.dedup};' 'KDup:widget_twice{6};'
reject 'conflicting types' "$tilly" check "$tmp/input.tly"
printf '%s\n' 'int widget_twice(int x);' >"$root/support/dup_b.h"

cp "$root/demo/pack-ops-set.inc" "$tmp/outside.h"
ln -s "$tmp/outside.h" "$root/pack-escape.inc"
program 'G:ImportKernel(Bad){kernels.vendor.escape};'
reject 'escapes configured root' "$tilly" check "$tmp/input.tly"
printf '%s\n' 'int broken( {' >"$root/pack-syntax.inc"
program 'G:ImportKernel(Bad){kernels.vendor.syntax};'
reject 'failed:' "$tilly" check "$tmp/input.tly"

program "$local_import" 'KFoo:widget_difference{1,1};'
reject_case 'TILLY_KERNEL_PATH' env TILLY_KERNEL_PATH= "$tilly" check "$tmp/input.tly"
reject_case 'empty' env TILLY_KERNEL_PATH=":$root" "$tilly" check "$tmp/input.tly"
mkdir "$tmp/invalid"
reject '/.tilly:' env TILLY_KERNEL_PATH="$root:$tmp/invalid" "$tilly" check "$tmp/input.tly"
printf '%s\n' 'return { version = 2, namespace = "invalid" }' >"$tmp/invalid/.tilly"
reject 'expected manifest version = 1' env TILLY_KERNEL_PATH="$tmp/invalid:$root" "$tilly" check "$tmp/input.tly"
printf '%s\n' 'return { version = 1, namespace = "invalid", typo = true }' >"$tmp/invalid/.tilly"
reject 'unknown manifest field' env TILLY_KERNEL_PATH="$tmp/invalid:$root" "$tilly" check "$tmp/input.tly"
printf '%s\n' 'return { version = 1, namespace = "invalid", inline = "force" }' >"$tmp/invalid/.tilly"
reject 'inline: expected' env TILLY_KERNEL_PATH="$tmp/invalid:$root" "$tilly" check "$tmp/input.tly"
printf '%s\n' 'while true do end' >"$tmp/invalid/.tilly"
reject '/.tilly:' env TILLY_KERNEL_PATH="$tmp/invalid:$root" "$tilly" check "$tmp/input.tly"

# A companion that names no existing file fails during resolution, even in
# check mode; a companion that exists but does not define the declared symbol
# fails only when the bridge is linked.
program 'G:ImportKernel(KMissing){kernels.vendor.missing};' 'KMissing:widget_absent{1};'
reject 'absent.c' "$tilly" check "$tmp/input.tly"

# Manifest validation.  `bad` is a standalone root with one matching header.
bad="$tmp/bad"
mkdir -p "$bad/demo" "$bad/library" "$tmp/outside"
printf '%s\n' 'static inline int bad_value(void) { return 1; }' >"$bad/demo/x.h"
printf '%s\n' '/* placed outside the header root */' >"$tmp/outside.h"
ln -s "$tmp/outside" "$bad/escape"
ln -s "$tmp/outside.h" "$bad/outside.h"
printf '%s\n' '/* not a directory */' >"$bad/notadir"
printf '%s\n' '/* unsupported companion extension */' >"$bad/library/x.txt"
bad_program() { program 'G:ImportKernel(KBad){kernels.bad.demo.x};'; }
bad_check() {
    expected=$1
    bad_program
    reject "$expected" env TILLY_KERNEL_PATH="$bad" "$tilly" check "$tmp/input.tly"
}
bad_check_case() {
    pattern=$1
    bad_program
    reject_case "$pattern" env TILLY_KERNEL_PATH="$bad" "$tilly" check "$tmp/input.tly"
}
printf '%s\n' 'return { version = 1 }' >"$bad/.tilly"
bad_program
if env TILLY_KERNEL_PATH="$bad" "$tilly" check "$tmp/input.tly" >"$tmp/out" 2>"$tmp/err"; then
    echo "missing namespace manifest unexpectedly succeeded" >&2
    exit 1
fi
grep -E -i 'namespace' "$tmp/err" >/dev/null || { cat "$tmp/err" >&2; exit 1; }
grep -F '.tilly' "$tmp/err" >/dev/null || { cat "$tmp/err" >&2; exit 1; }
printf '%s\n' 'return { version = 1, namespace = "bad", suffix = "h" }' >"$bad/.tilly"
bad_check_case 'suffix|affix'
printf '%s\n' 'return { version = 1, namespace = "bad", prefix = "bad/inc" }' >"$bad/.tilly"
bad_check_case 'prefix|affix'
printf '%s\n' 'return { version = 1, namespace = "bad", overrides = { ["demo.x"] = { companions = { "c.c" } } } }' >"$bad/.tilly"
bad_check 'library_root'
printf '%s\n' 'return { version = 1, namespace = "bad", library_root = "notadir", overrides = { ["demo.x"] = { companions = { "c.c" } } } }' >"$bad/.tilly"
bad_check 'library_root'
printf '%s\n' 'return { version = 1, namespace = "bad", library_root = "library", overrides = { ["demo.x"] = { companions = { "x.txt" } } } }' >"$bad/.tilly"
bad_check 'companion'
printf '%s\n' 'return { version = 1, namespace = "bad", overrides = { ["demo.x"] = { link_declarations = true } } }' >"$bad/.tilly"
bad_check 'link_declarations'
printf '%s\n' 'return { version = 1, namespace = "bad", defines = { "1BAD=2" } }' >"$bad/.tilly"
bad_check_case 'macro|define'
printf '%s\n' 'return { version = 1, namespace = "bad", link = { "-lm" } }' >"$bad/.tilly"
bad_check_case 'library name|link'
printf '%s\n' 'return { version = 1, namespace = "bad", overrides = { ["demo.x"] = { typo = true } } }' >"$bad/.tilly"
bad_check_case 'override|unknown|unsupported|recognized'
printf '%s\n' 'return { version = 1, namespace = "bad", overrides = { ["bad..name"] = {} } }' >"$bad/.tilly"
bad_check_case 'override|invalid name|qualified'
printf '%s\n' 'return { version = 1, namespace = "bad", include_dirs = { "/etc" } }' >"$bad/.tilly"
bad_check_case 'relative'
printf '%s\n' 'return { version = 1, namespace = "bad", include_dirs = { "../library" } }' >"$bad/.tilly"
bad_check_case 'parent|\.\.'
printf '%s\n' 'return { version = 1, namespace = "bad", overrides = { ["demo.x"] = { export_from = { "../outside.h" } } } }' >"$bad/.tilly"
bad_check_case 'parent|\.\.'
printf '%s\n' 'return { version = 1, namespace = "bad", include_dirs = { "escape" } }' >"$bad/.tilly"
bad_check_case 'escape|outside|permitted|confined'
printf '%s\n' 'return { version = 1, namespace = "bad", overrides = { ["demo.x"] = { export_from = { "outside.h" } } } }' >"$bad/.tilly"
bad_check_case 'escape|outside|permitted|confined'

# Tool discovery, timeout validation, and the timeout itself.
program "$local_import" 'KFoo:widget_difference{1,1};'
reject_case 'cephyr' env TILLY_CEPHYR="$tmp/no-cephyr" "$tilly" check "$tmp/input.tly"
for value in 0 -1 nope 4000; do
    reject_case 'TIMEOUT|tim(e|ed) ?out|timeout|time limit' \
        env TILLY_KERNEL_TIMEOUT="$value" "$tilly" run "$tmp/input.tly"
done
cat >"$tmp/slow-cc" <<'SH'
#!/bin/sh
sleep 5
SH
chmod +x "$tmp/slow-cc"
reject_case 'TIMEOUT|tim(e|ed) ?out|timeout|time limit' \
    env TILLY_KERNEL_TIMEOUT=1 TILLY_KERNEL_CC="$tmp/slow-cc" "$tilly" run "$tmp/input.tly"
env TILLY_KERNEL_TIMEOUT=3600 "$tilly" run "$tmp/input.tly" >"$tmp/out"
expect_line 0

# Duplicate and relative roots, and programs that never import a kernel.
env TILLY_KERNEL_PATH="$root:$root:$other:$millstone" "$tilly" run "$tmp/input.tly" >"$tmp/out"
expect_line 0
program "$local_import" 'KFoo:widget_difference{10,4};'
cp "$tmp/input.tly" "$tmp/relative.tly"
(cd "$tmp" && env TILLY_KERNEL_PATH="first kernels" "$tilly" run relative.tly >"$tmp/out")
expect_line 6
cat >"$tmp/nokernel.tly" <<'TLY'
G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "No kernels"
};
Expr:Eval{6 * 7};
TLY
env TILLY_KERNEL_PATH="$tmp/invalid" TILLY_ALLOW_NATIVE_KERNELS=0 \
    "$tilly" run "$tmp/nokernel.tly" >"$tmp/out"
expect_line 42

# A companion may be projected but must actually link at run time.
printf '%s\n' 'int not_the_declared_function(void) { return 0; }' >"$tmp/library/operations.c"
program 'G:ImportKernel(KAlt){kernels.vendor.alternative};' 'KAlt:widget_companion{21};'
"$tilly" check "$tmp/input.tly" >"$tmp/out"
expect_line OK
reject 'widget_companion' "$tilly" run "$tmp/input.tly"
