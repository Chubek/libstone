"""End-to-end tests for Cephyr's freestanding WebAssembly target."""
import argparse
import ctypes
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("cephyr", type=Path)
parser.add_argument("--node", default="")
parser.add_argument("--library", type=Path)
# The freestanding Wasm stdlib header directory. The wasm32 profile adds no
# standard headers automatically; a user opts in by passing -I <this path>.
parser.add_argument("--headers",
                    default=str(Path(__file__).resolve().parent.parent / "stdlib" / "wasm" / "include"),
                    help="freestanding Wasm stdlib include directory (used with -I)")
args = parser.parse_args()
target = "--target=wasm32-unknown-unknown"

fixture = r"""
#if __STDC_HOSTED__ || !defined(__wasm__) || !defined(__wasm32__) || !defined(__ILP32__) || defined(__LP64__)
#error expected the freestanding ILP32 preset
#endif
#if __SIZEOF_INT__ != 4 || __SIZEOF_LONG__ != 4 || __SIZEOF_LONG_LONG__ != 8 || __SIZEOF_POINTER__ != 4
#error incorrect predefined target sizes
#endif
_Static_assert(sizeof(int) == 4 && sizeof(long) == 4, "ILP32");
_Static_assert(sizeof(long long) == 8 && sizeof(2147483648L) == 8, "wide integers");
_Static_assert(_Generic(sizeof(long), unsigned int: 1, default: 0), "size type");
static long twice(long x);

long sum_to(long n) {
    long sum = 0;
    for (long i = 1; i <= n; ++i)
        sum += i;
    return sum;
}
long pick(long x) {
    return x < 0 ? twice(-x) : x + 1;
}
static long twice(long x) { return x * 2; }
unsigned long div32(unsigned long x) { return x / 3U; }
long long div64(long long x) { return x / 3LL; }
long long rem64(long long x) { return x % 3LL; }
int narrow(signed char x, unsigned short y) { return x + y; }
int rank(void) { return (long)-1 < 1U; }
_Bool logic(int x, int y) { return x != 0 && (y != 0 || x == 9); }
long recurse(long n) { return n < 2 ? 1 : n * recurse(n - 1); }
int block_scope_callee();
int call_block_scope(void) {
    int block_scope_callee(int);
    return block_scope_callee(42);
}
int block_scope_callee(int x) { return x; }
static int falls_through(void) {}
int discard_fallthrough_result(void) {
    falls_through();
    return 42;
}
static void noop(void) { return; }
int labels(int x) {
    int a = 0;
top:
    if (x == 0) goto end;
    a += x--;
    goto top;
end:
    noop();
    return a;
}
int choice(int code) {
    int r = 0;
    switch (code) {
        case 1: r = 3; /* fall through */
        case 2: r += 5; break;
        default: r = -1;
    }
    return r;
}
int shortcircuit(int x) {
    int n = 0;
    (x && ++n);
    (x || ++n);
    return n;
}
unsigned long long widen(unsigned long x) { return x; }
long long sign_widen(long x) { return x; }
unsigned char truncate(unsigned long long x) { return (unsigned char)x; }
_Bool truth64(long long x) { return (_Bool)x; }
unsigned long long shift64(unsigned long long x, unsigned int n) { return x >> n; }
int loop_control(int n) {
    int total = 0;
    for (int i = 0; i < n; ++i) {
        if (i == 6) break;
        if (i % 2 == 0) continue;
        total += i;
    }
    return total;
}
"""

# A translation unit that opts in to the freestanding Wasm stdlib headers via
# -I and checks their typedefs/limits describe wasm32 ILP32, not Linux LP64.
# It stays inside the Wasm integer profile: integer locals, fixed signatures,
# and compile-time assertions only. Wrong (LP64) headers fail at compile time
# via the #if / _Static_assert checks below.
header_fixture = r"""
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#if __SIZEOF_INT__ != 4 || __SIZEOF_LONG__ != 4 || __SIZEOF_LONG_LONG__ != 8 || __SIZEOF_POINTER__ != 4
#error wasm32 predefined sizes are not ILP32
#endif
#if CHAR_BIT != 8
#error CHAR_BIT must be 8
#endif
#if INT_MAX != 2147483647 || UINT_MAX != 4294967295U
#error int limits must be 32-bit
#endif
#if LONG_MAX != 2147483647L || ULONG_MAX != 4294967295UL
#error long limits must be ILP32, not LP64
#endif
#if INT32_MAX != 2147483647 || UINT32_MAX != 4294967295U
#error int32/uint32 limits
#endif
#if INT64_MAX != 9223372036854775807LL
#error int64 limits
#endif
#if SIZE_MAX != 4294967295U
#error SIZE_MAX must be 32-bit, not LP64
#endif

_Static_assert(sizeof(long) == 4, "ILP32 long");
_Static_assert(sizeof(size_t) == 4, "32-bit size_t");
_Static_assert(sizeof(int32_t) == 4, "int32_t is 32-bit");
_Static_assert(sizeof(uint32_t) == 4, "uint32_t is 32-bit");
_Static_assert(sizeof(int64_t) == 8, "int64_t is 64-bit");
_Static_assert(sizeof(uint64_t) == 8, "uint64_t is 64-bit");

int32_t add_i32(int32_t a, int32_t b) { return a + b; }
int32_t max_i32(void) { return INT32_MAX; }
long long_is_32(void) { return LONG_MAX; }
size_t size_of_int(void) { return sizeof(int); }
int64_t add_i64(int64_t a, int64_t b) { return a + b; }
int64_t max_i64(void) { return INT64_MAX; }
"""


def section_ids(wasm):
    """Check section framing even when no Wasm runtime is available."""
    assert wasm.startswith(b"\0asm\1\0\0\0")
    pos = 8
    while pos < len(wasm):
        section_id = wasm[pos]
        pos += 1
        length = 0
        for shift in range(0, 35, 7):
            assert pos < len(wasm), "truncated section length"
            byte = wasm[pos]
            pos += 1
            length |= (byte & 0x7f) << shift
            if byte < 0x80:
                break
        else:
            raise AssertionError("section length exceeds five bytes")
        pos += length
        assert pos <= len(wasm), f"truncated section {section_id}"
        yield section_id


with tempfile.TemporaryDirectory() as work:
    cwd = Path(work)

    def invoke(*argv, ok=True, diagnostic=None, stdin=None):
        proc = subprocess.run([str(args.cephyr.resolve()), *map(str, argv)], cwd=cwd,
                              input=stdin, capture_output=True, timeout=30)
        err = proc.stderr.decode(errors="replace")
        if ok and proc.returncode:
            raise AssertionError(f"{argv}: {err}")
        if not ok and (proc.returncode <= 0 or (diagnostic and diagnostic not in err)):
            raise AssertionError(f"expected {diagnostic!r}: {argv}, status={proc.returncode}: {err}")
        return proc.stdout

    code = cwd / "fixture.c"
    code.write_text(fixture)
    assert invoke(target, "-fsyntax-only", code) == b""
    assert set(cwd.iterdir()) == {code}
    ast = json.loads(invoke(target, "--emit-ast=json", code))
    assert "sum_to" in json.dumps(ast)
    invoke(target, code)
    wasm = cwd / "a.wasm"
    after = wasm.read_bytes()
    sections = set(section_ids(after))
    assert {1, 3, 7, 10} <= sections  # types, functions, exports, code
    assert 8 not in sections  # no start function
    invoke("--target=wasm32", "-o", "alias.wasm", code)
    assert (cwd / "alias.wasm").read_bytes() == after
    invoke(target, "-o", "stdin.wasm", "-", stdin=fixture.encode())
    assert (cwd / "stdin.wasm").read_bytes() == after
    assert invoke(target, "-o", "-", code, ok=False,
                  diagnostic="binary output to stdout is not supported") == b""
    wat = invoke(target, "-S", "-o", "-", code).decode()
    assert "(module" in wat and '"sum_to"' in wat and '"twice"' not in wat
    invoke(target, "-S", code)
    assert (cwd / "fixture.wat").read_text() == wat
    invoke(target, "-S", "-", stdin=fixture.encode())
    assert (cwd / "a.wat").read_text() == wat
    preprocessed = invoke(target, "-E", "-P", code)
    assert b"#error" not in preprocessed and b"sum_to" in preprocessed
    (cwd / "fixture.i").write_bytes(preprocessed)
    invoke(target, "-o", "preprocessed.wasm", "fixture.i")
    assert (cwd / "preprocessed.wasm").read_bytes() == after

    unresolved = "extern int outside(int); int f(int x) { return outside(x); }"
    other = cwd / "unsupported.c"
    for source, diagnostic in [
        (unresolved, "function 'outside' is not defined in this translation unit"),
        ("int *f(int *x) { return x; }", "pointer declarators"),
        ("float twice(float x) { return x + x; }", "floating"),
        ("int global = 1; int f(void) { return global; }", "file-scope objects"),
        ("int f(void) { volatile int n = 1; return n; }", "nonvolatile"),
        ("int f(void) { int n[2]; n[0] = 4; return n[0]; }", "integer locals"),
        ("int f(void) { return sizeof(&f); }", "address-of"),
        ("int f(void) { int x = 42; return *&x; }", "address-of"),
        ("int f(int x, ...) { return x; }", "fixed integer or void function signature"),
    ]:
        other.write_text(source)
        invoke(target, "-o", wasm, other, ok=False, diagnostic=diagnostic)
        assert wasm.read_bytes() == after
    other.write_text(unresolved)
    wat_path = cwd / "fixture.wat"
    invoke(target, "-S", "-o", wat_path, other, ok=False, diagnostic="cephyr.wasm.link")
    assert wat_path.read_text() == wat
    missing = cwd / "failed.wasm"
    invoke(target, "-o", missing, other, ok=False, diagnostic="cephyr.wasm.link")
    assert not missing.exists()
    invoke(target, "-c", code, ok=False, diagnostic="cephyr.wasm.stage")
    invoke(target, "-O2", code, ok=False, diagnostic="cephyr.wasm.options")
    invoke(target, "-fhosted", code, ok=False, diagnostic="cephyr.wasm.target")
    invoke(target, code, code, ok=False, diagnostic="cephyr.wasm.input")
    if args.library:
        library = ctypes.CDLL(str(args.library.resolve()))
        pointer, text, size = ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t

        class Request(ctypes.Structure):
            _fields_ = [
                ("struct_size", size), ("argc", size), ("argv", ctypes.POINTER(text)),
                ("stdin_data", text), ("stdin_size", size), ("resource_root", text),
                ("archon_root", text), ("sdk", pointer), ("reserved", pointer),
            ]

        library.cephyr_compile.argtypes = [ctypes.POINTER(Request), ctypes.POINTER(pointer)]
        library.cephyr_compile.restype = ctypes.c_int
        library.cephyr_result_output.argtypes = [pointer, ctypes.POINTER(size)]
        library.cephyr_result_output.restype = pointer
        library.cephyr_result_diagnostics.argtypes = [pointer, ctypes.POINTER(size)]
        library.cephyr_result_diagnostics.restype = pointer
        library.cephyr_result_destroy.argtypes = [pointer]
        library.cephyr_result_destroy.restype = None

        def capture(source):
            call = (text * 4)(b"--target=wasm32", b"-o", b"-", b"-")
            source = source.encode()
            request = Request(ctypes.sizeof(Request), len(call), call, source, len(source))
            result = pointer()
            try:
                status = library.cephyr_compile(ctypes.byref(request), ctypes.byref(result))
                assert result, f"embedding returned no result ({status})"

                def read_bytes(accessor):
                    length = size()
                    ptr = accessor(result, ctypes.byref(length))
                    assert ptr or not length.value
                    return ctypes.string_at(ptr, length.value) if ptr else b""

                return (status, read_bytes(library.cephyr_result_output),
                        read_bytes(library.cephyr_result_diagnostics))
            finally:
                library.cephyr_result_destroy(result)

        status, output, diagnostics = capture(fixture)
        assert status == 0, f"embedding failed ({status}): {diagnostics!r}"
        assert output == after
        status, output, diagnostics = capture(unresolved)
        assert status == 1, f"expected CEPHYR_COMPILE_ERROR, got {status}: {diagnostics!r}"
        assert not output
        assert b"cephyr.wasm.link" in diagnostics

    if args.node:
        script = cwd / "run.cjs"
        script.write_text("""
const fs = require('node:fs');
const assert = require('node:assert/strict');
const bytes = fs.readFileSync(process.argv[2]);
assert(WebAssembly.validate(bytes));
const mod = new WebAssembly.Module(bytes);
assert.deepEqual(WebAssembly.Module.imports(mod), []);
const {exports: x} = new WebAssembly.Instance(mod);
assert.equal(x.twice, undefined);
assert.equal(x.sum_to(9), 45);
assert.equal(x.pick(-7), 14);
assert.equal(x.pick(7), 8);
assert.equal(x.div32(-1), 1431655765);
assert.equal(x.div64(-19n), -6n);
assert.equal(x.rem64(-19n), -1n);
assert.equal(x.narrow(-1, 65535), 65534);
assert.equal(x.rank(), 0);
assert.equal(x.logic(9, 0), 1);
assert.equal(x.logic(0, 1), 0);
assert.equal(x.recurse(5), 120);
assert.equal(x.call_block_scope(), 42);
assert.equal(x.discard_fallthrough_result(), 42);
assert.equal(x.labels(6), 21);
assert.equal(x.choice(1), 8);
assert.equal(x.choice(2), 5);
assert.equal(x.choice(3), -1);
assert.equal(x.shortcircuit(0), 1);
assert.equal(x.shortcircuit(1), 1);
assert.equal(x.widen(-1), 4294967295n);
assert.equal(x.sign_widen(-1), -1n);
assert.equal(x.truncate(0x100000000abn), 171);
assert.equal(x.truth64(1n << 32n), 1);
assert.equal(x.truth64(0n), 0);
assert.equal(x.shift64(0x8000000000000000n, 63), 1n);
assert.equal(x.loop_control(0), 0);
assert.equal(x.loop_control(4), 4);
assert.equal(x.loop_control(10), 9);
""")
        subprocess.run([args.node, str(script), str(wasm)], cwd=cwd, check=True, timeout=15)
    else:
        print("Skipping Wasm runtime assertions (Node not available)")

    # --- Freestanding Wasm stdlib headers: opt in with -I -------------------
    # The wasm32 profile adds no standard headers automatically. These checks
    # live in cephyr.wasm so the focused CTest regression covers them, and skip
    # cleanly until the headers worker places stdlib/wasm/include.
    headers = Path(args.headers)
    required_headers = ["limits.h", "stddef.h", "stdint.h"]
    if not all((headers / name).is_file() for name in required_headers):
        print(f"Skipping Wasm stdlib header checks ({headers} lacks {required_headers})")
    else:
        header_code = cwd / "headers.c"
        header_code.write_text(header_fixture)
        header_wasm = cwd / "headers.wasm"
        invoke(target, "-I", headers, "-o", header_wasm, header_code)
        data = header_wasm.read_bytes()
        assert data.startswith(b"\0asm\1\0\0\0")
        sections = set(section_ids(data))
        assert {1, 3, 7, 10} <= sections  # types, functions, exports, code
        assert 2 not in sections  # no imports
        assert 8 not in sections  # no start function
        wat_headers = invoke(target, "-I", headers, "-S", "-o", "-", header_code).decode()
        for exported in ("add_i32", "max_i32", "long_is_32", "size_of_int", "add_i64", "max_i64"):
            assert f'"{exported}"' in wat_headers, f"missing export {exported}"
        # No headers are added by default: the same source must fail without -I,
        # and a pre-existing output must survive the failed compilation.
        no_include = cwd / "headers_no_include.wasm"
        no_include.write_bytes(b"sentinel")
        invoke(target, "-o", no_include, header_code, ok=False, diagnostic="not found")
        assert no_include.read_bytes() == b"sentinel"
        if args.node:
            run_headers = cwd / "run_headers.cjs"
            run_headers.write_text("""
const fs = require('node:fs');
const assert = require('node:assert/strict');
const bytes = fs.readFileSync(process.argv[2]);
assert(WebAssembly.validate(bytes));
const mod = new WebAssembly.Module(bytes);
assert.deepEqual(WebAssembly.Module.imports(mod), []);
const {exports: x} = new WebAssembly.Instance(mod);
// 32-bit header typedefs/products must be Wasm i32 (JS number), not i64.
assert.equal(typeof x.add_i32(20, 22), 'number');
assert.equal(x.add_i32(20, 22), 42);
assert.equal(x.max_i32(), 2147483647);
assert.equal(typeof x.max_i32(), 'number');
assert.equal(x.long_is_32(), 2147483647);
assert.equal(typeof x.long_is_32(), 'number');
assert.equal(x.size_of_int(), 4);
assert.equal(typeof x.size_of_int(), 'number');
// 64-bit header typedefs must be Wasm i64 (JS BigInt).
assert.equal(x.add_i64(1n, 2n), 3n);
assert.equal(typeof x.add_i64(1n, 2n), 'bigint');
assert.equal(x.max_i64(), 9223372036854775807n);
""")
            subprocess.run([args.node, str(run_headers), str(header_wasm)],
                           cwd=cwd, check=True, timeout=15)
        else:
            print("Skipping Wasm stdlib header runtime assertions (Node not available)")
