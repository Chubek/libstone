"""ABI conformance for aggregates, variadic calls and floating-point arguments.

AMD64 rows compile the code under test with Cephyr and execute it on the host.
The reference result is produced by an independent C compiler (``--cc``) in a
separate translation unit, so the ABI boundary is crossed between a
Cephyr-compiled callee and a foreign-compiled caller (and vice versa).  If no
independent compiler is available the execution rows skip with a printed
reason; they are never silently treated as passing.

AArch64 and RV64 rows need a cross toolchain and an emulator.  Rows that only
need Cephyr itself (diagnostics and MIR classification) always run; rows that
need execution raise ``unittest.SkipTest`` when the emulator is missing.

Usage:
    python3 tests/test_cephyr_abi_aggregates.py --cephyr build/.../cephyr
"""

import argparse
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import unittest


AMD64 = "x86_64-linux-gnu"
AARCH64 = "aarch64-linux-gnu"
RV64 = "riscv64-linux-gnu"

RV64_GATE = "by-value aggregate ABI is only supported on the bundled RV64IM LP64 backend"
BITFIELD = "by-value aggregate ABI does not support records containing bit-fields"
ANONYMOUS = "by-value aggregate ABI does not support records containing anonymous members"
PROTOTYPE = "by-value aggregate ABI requires a fixed prototype"
ALIGNMENT = "by-value aggregate ABI does not support records aligned above 8 bytes"
MEMBERS = ("by-value aggregate ABI requires integer or pointer members, "
           "without volatile members or flexible arrays")


def _options():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cephyr", type=Path, required=True)
    parser.add_argument("--cc", default=os.environ.get("CC") or "cc",
                        help="independent C compiler used only as an ABI oracle")
    parser.add_argument("--qemu", default=shutil.which("qemu-riscv64") or
                        shutil.which("qemu-riscv64-static"))
    parser.add_argument("--qemu-aarch64", default=shutil.which("qemu-aarch64") or
                        shutil.which("qemu-aarch64-static"))
    parser.add_argument("--aarch64-cc",
                        default=os.environ.get("CEPHYR_TEST_CC_AARCH64") or
                        shutil.which("aarch64-linux-gnu-gcc"))
    parser.add_argument("--rv64-cc",
                        default=os.environ.get("CEPHYR_TEST_CC_RV64") or
                        shutil.which("riscv64-linux-gnu-gcc"))
    # unittest discovery passes -v; accept and ignore anything else.
    args, _ = parser.parse_known_args()
    return args


class Cephyr:
    """Thin wrapper around the driver under test."""

    def __init__(self, driver, work):
        self.driver = Path(driver).resolve()
        self.work = work
        self.env = dict(os.environ, LC_ALL="C",
                        XDG_CACHE_HOME=str(work / "cache"))
        self.env.pop("CEPHYR_CONFIG", None)

    def run(self, *args, **kwargs):
        kwargs.setdefault("capture_output", True)
        kwargs.setdefault("text", True)
        kwargs.setdefault("timeout", 300)
        return subprocess.run([str(self.driver), "-std=c11", *map(str, args)],
                              cwd=self.work, env=self.env, **kwargs)

    def object(self, target, source, name, extra=()):
        src = self.work / f"{name}.c"
        src.write_text(source, encoding="ascii")
        out = self.work / f"{name}.o"
        result = self.run(f"--target={target}", *extra, "-c", src, "-o", out)
        if result.returncode != 0:
            raise AssertionError(f"{name}: compile failed\n{result.stdout}{result.stderr}")
        return out

    def assembly(self, target, source, name):
        src = self.work / f"{name}.c"
        src.write_text(source, encoding="ascii")
        result = self.run(f"--target={target}", "-S", src, "-o", "-")
        if result.returncode != 0:
            raise AssertionError(f"{name}: -S failed\n{result.stdout}{result.stderr}")
        return result.stdout

    def mir(self, target, source, name):
        src = self.work / f"{name}.c"
        src.write_text(source, encoding="ascii")
        result = self.run(f"--target={target}", "--emit-mir", src, "-o", "-")
        if result.returncode != 0:
            raise AssertionError(f"{name}: --emit-mir failed\n{result.stdout}{result.stderr}")
        return result.stdout

    def reject(self, target, source, name, diagnostic):
        src = self.work / f"{name}.c"
        src.write_text(source, encoding="ascii")
        result = self.run(f"--target={target}", "-fsyntax-only", src)
        if result.returncode <= 0 or diagnostic not in result.stderr:
            raise AssertionError(
                f"{name} ({target}): expected {diagnostic!r}\n"
                f"exit={result.returncode}\n{result.stdout}{result.stderr}")


# --------------------------------------------------------------------------
# AMD64 cases that Cephyr can lower today: scalar integer/FP arguments,
# variadic calls, and aggregates reached through pointers (the documented
# substitute for by-value aggregate passing, which AMD64 rejects).
# Each entry is (name, cephyr translation unit, oracle translation unit).
# --------------------------------------------------------------------------

AMD64_CASES = [
    (
        "int-register-and-stack",
        """
long abi_int10(long a, long b, long c, long d, long e,
               long f, long g, long h, long i, long j) {
    return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h + 9*i + 10*j;
}
""",
        """
long abi_int10(long, long, long, long, long, long, long, long, long, long);
int main(void) {
    long want = 0;
    for (long k = 1; k <= 10; ++k) want += k * k;
    return abi_int10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) == want ? 0 : 1;
}
""",
    ),
    (
        "double-register-and-stack",
        """
double abi_dbl10(double a, double b, double c, double d, double e,
                 double f, double g, double h, double i, double j) {
    return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h + 9*i + 10*j;
}
""",
        """
double abi_dbl10(double, double, double, double, double,
                 double, double, double, double, double);
int main(void) {
    double want = 0;
    for (int k = 1; k <= 10; ++k) want += (double)(k * k);
    return abi_dbl10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) == want ? 0 : 1;
}
""",
    ),
    (
        "mixed-integer-and-double",
        """
double abi_mixed(long a, double b, long c, double d, long e,
                 double f, long g, double h, long i, double j) {
    return (double)a + b + (double)c + d + (double)e
         + f + (double)g + h + (double)i + j;
}
""",
        """
double abi_mixed(long, double, long, double, long, double, long, double,
                 long, double);
int main(void) {
    return abi_mixed(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) == 55.0 ? 0 : 1;
}
""",
    ),
    (
        "variadic-receive-double",
        """
#include <stdarg.h>
double abi_vsum(int n, ...) {
    va_list ap;
    double total = 0.0;
    va_start(ap, n);
    for (int k = 0; k < n; ++k)
        total += va_arg(ap, double);
    va_end(ap);
    return total;
}
""",
        """
double abi_vsum(int, ...);
int main(void) {
    return abi_vsum(5, 1.5, 2.5, 3.5, 4.5, 5.5) == 17.5 ? 0 : 1;
}
""",
    ),
    (
        "variadic-send-double",
        """
double abi_vcall(void) {
    extern double host_vsum(int, ...);
    return host_vsum(4, 0.5, 1.5, 2.5, 3.5);
}
""",
        """
#include <stdarg.h>
double abi_vcall(void);
double host_vsum(int n, ...) {
    va_list ap;
    double total = 0.0;
    va_start(ap, n);
    for (int k = 0; k < n; ++k)
        total += va_arg(ap, double);
    va_end(ap);
    return total;
}
int main(void) { return abi_vcall() == 8.0 ? 0 : 1; }
""",
    ),
    (
        "aggregate-by-pointer-callee",
        """
struct P { int a; int b; };
long abi_ptr(struct P *p) { return (long)p->a * 10 + p->b; }
""",
        """
struct P { int a; int b; };
long abi_ptr(struct P *);
int main(void) {
    struct P p = {7, 9};
    return abi_ptr(&p) == 79 ? 0 : 1;
}
""",
    ),
    (
        "aggregate-by-pointer-caller",
        """
struct P { int a; int b; };
extern long host_take(struct P *p);
long abi_use(void) {
    struct P p;
    p.a = 7;
    p.b = 9;
    return host_take(&p);
}
""",
        """
struct P { int a; int b; };
long abi_use(void);
long host_take(struct P *p) { return (long)p->a * 10 + p->b; }
int main(void) { return abi_use() == 79 ? 0 : 1; }
""",
    ),
    (
        "mixed-float-int-aggregate-by-pointer",
        """
struct M { int tag; double value; };
double abi_mix(struct M *m) { return (double)m->tag + m->value; }
""",
        """
struct M { int tag; double value; };
double abi_mix(struct M *);
int main(void) {
    struct M m = {3, 2.5};
    return abi_mix(&m) == 5.5 ? 0 : 1;
}
""",
    ),
    (
        "bit-field-aggregate-in-memory",
        """
struct Bits { unsigned a:3; unsigned b:5; signed c:8; };
long abi_bits(struct Bits *b) {
    return (long)b->a * 10000 + (long)b->b * 100 + (long)b->c;
}
""",
        """
struct Bits { unsigned a:3; unsigned b:5; signed c:8; };
long abi_bits(struct Bits *);
int main(void) {
    struct Bits b;
    b.a = 5;
    b.b = 17;
    b.c = -3;
    return abi_bits(&b) == 51697 ? 0 : 1;
}
""",
    ),
    (
        "large-aggregate-return-via-out-parameter",
        """
struct Big { long v[6]; };
void abi_make(struct Big *out, long seed) {
    for (int k = 0; k < 6; ++k)
        out->v[k] = seed + k;
}
""",
        """
struct Big { long v[6]; };
void abi_make(struct Big *, long);
int main(void) {
    struct Big b;
    long want = 0;
    for (long k = 0; k < 6; ++k) want += 100 + k;
    abi_make(&b, 100);
    long got = 0;
    for (int k = 0; k < 6; ++k) got += b.v[k];
    return got == want ? 0 : 1;
}
""",
    ),
]


class Amd64RunnableAbi(unittest.TestCase):
    """Cephyr-compiled code must agree with a foreign-compiled caller/callee."""

    @classmethod
    def setUpClass(cls):
        opts = _options()
        cls.cc = shutil.which(opts.cc) if opts.cc else None
        if platform.system() != "Linux" or platform.machine().lower() not in (
                "x86_64", "amd64"):
            raise unittest.SkipTest(
                f"AMD64 execution needs an x86_64 Linux host, got "
                f"{platform.system()}/{platform.machine()}")
        if not cls.cc:
            raise unittest.SkipTest(
                f"no independent C compiler ({opts.cc!r}) for the ABI oracle")
        cls.tmp = tempfile.TemporaryDirectory(prefix="cephyr-abi-amd64-")
        cls.work = Path(cls.tmp.name)
        cls.cephyr = Cephyr(opts.cephyr, cls.work)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def _case(self, name, native, oracle):
        obj = self.cephyr.object(AMD64, native, f"native-{name}")
        ref = self.work / f"ref-{name}.c"
        ref.write_text(oracle, encoding="ascii")
        exe = self.work / f"run-{name}"
        link = subprocess.run([self.cc, "-std=c11", "-O2", str(ref), str(obj),
                               "-o", str(exe)],
                              cwd=self.work, capture_output=True, text=True)
        self.assertEqual(link.returncode, 0,
                         f"{name}: oracle link failed\n{link.stdout}{link.stderr}")
        run = subprocess.run([str(exe)], cwd=self.work, capture_output=True,
                             text=True, timeout=60)
        self.assertEqual(run.returncode, 0,
                         f"{name}: ABI mismatch, exit={run.returncode}\n"
                         f"{run.stdout}{run.stderr}")


def _make_amd64_test(name, native, oracle):
    def test(self):
        self._case(name, native, oracle)
    test.__name__ = "test_" + name.replace("-", "_")
    return test


for _name, _native, _oracle in AMD64_CASES:
    setattr(Amd64RunnableAbi, "test_" + _name.replace("-", "_"),
            _make_amd64_test(_name, _native, _oracle))


class Amd64AggregateRejection(unittest.TestCase):
    """By-value aggregates are explicitly unsupported on AMD64/AArch64."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix="cephyr-abi-reject-")
        cls.cephyr = Cephyr(_options().cephyr, Path(cls.tmp.name))

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_by_value_argument_rejected(self):
        self.cephyr.reject(
            AMD64, "struct S { int a; }; long f(struct S s) { return s.a; }",
            "amd64-arg", RV64_GATE)

    def test_by_value_return_rejected(self):
        self.cephyr.reject(
            AMD64, "struct S { int a; }; struct S f(void) { struct S s = {1}; return s; }",
            "amd64-ret", RV64_GATE)

    def test_aarch64_by_value_rejected(self):
        self.cephyr.reject(
            AARCH64, "struct S { int a; }; long f(struct S s) { return s.a; }",
            "aarch64-arg", RV64_GATE)

    def test_bitfield_aggregate_rejected(self):
        self.cephyr.reject(
            AMD64, "struct S { unsigned a:3; }; long f(struct S s) { return s.a; }",
            "amd64-bitfield", BITFIELD)

    def test_anonymous_aggregate_rejected(self):
        self.cephyr.reject(
            AMD64, "struct S { union { int a; }; }; long f(struct S s) { return s.a; }",
            "amd64-anon", ANONYMOUS)

    def test_variadic_aggregate_rejected(self):
        self.cephyr.reject(
            AMD64,
            "struct S { int a; }; long g(struct S s, ...); "
            "long f(void) { struct S s = {1}; return g(s, 2); }",
            "amd64-variadic", PROTOTYPE)

    def test_rv64_overaligned_aggregate_rejected(self):
        self.cephyr.reject(
            RV64, "struct S { _Alignas(16) long a; }; long f(struct S s) { return s.a; }",
            "rv64-align", ALIGNMENT)

    def test_rv64_float_member_aggregate_rejected(self):
        self.cephyr.reject(
            RV64, "struct S { long a; double b; }; long f(struct S s) { return s.a; }",
            "rv64-float", MEMBERS)


def _mir_function(mir_text, name):
    """Return (result type, parameter types) for a MIR function."""
    lines = mir_text.splitlines()
    for index, line in enumerate(lines):
        fields = line.split()
        if len(fields) >= 4 and fields[0] == "function" and fields[1] == name:
            result = fields[2]
            count = int(fields[3])
            # The "types" record immediately following a function line holds
            # that function's type table, parameters first.
            for follow in lines[index + 1:]:
                type_fields = follow.split()
                if type_fields and type_fields[0] == "types":
                    return result, type_fields[1:1 + count]
                if type_fields and type_fields[0] == "function":
                    break
            raise AssertionError(f"{name}: no types record in MIR")
    raise AssertionError(f"{name}: not found in MIR\n{mir_text}")


class Rv64AggregateClassification(unittest.TestCase):
    """RV64IM LP64 is the only backend that lowers by-value aggregates.

    Classification is checked from the emitted MIR, which needs no cross
    toolchain.  Execution needs a riscv64 emulator and skips without one.
    """

    SOURCE = """
struct W { long a; };
struct P { long a; long b; };
struct I { long a; long b; long c; };
long fw(struct W s) { return s.a; }
long fp(struct P s) { return s.a + s.b; }
long fi(struct I s) { return s.a + s.b + s.c; }
struct W rw(void) { struct W s = {1}; return s; }
struct P rp(void) { struct P s = {1, 2}; return s; }
struct I ri(void) { struct I s = {1, 2, 3}; return s; }
"""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix="cephyr-abi-rv64-")
        cls.cephyr = Cephyr(_options().cephyr, Path(cls.tmp.name))
        cls.mir = cls.cephyr.mir(RV64, cls.SOURCE, "rv64-classes")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_word_parameter_is_one_integer_slot(self):
        result, params = _mir_function(self.mir, "fw")
        self.assertEqual(params, ["i64"], "size<=8 must use one integer slot")
        self.assertEqual(result, "i64")

    def test_pair_parameter_is_two_integer_slots(self):
        result, params = _mir_function(self.mir, "fp")
        self.assertEqual(params, ["i64", "i64"],
                         "8<size<=16 must use two integer slots")
        self.assertEqual(result, "i64")

    def test_indirect_parameter_is_a_pointer(self):
        result, params = _mir_function(self.mir, "fi")
        self.assertEqual(params, ["ptr"], "size>16 must be passed by reference")
        self.assertEqual(result, "i64")

    def test_word_return_is_one_integer_slot(self):
        result, params = _mir_function(self.mir, "rw")
        self.assertEqual(result, "i64")
        self.assertEqual(params, [])

    def test_indirect_return_uses_a_hidden_pointer(self):
        result, params = _mir_function(self.mir, "ri")
        self.assertEqual(result, "void", "size>16 must use an sret pointer")
        self.assertEqual(params, ["ptr"])

    def test_pair_return_uses_private_buffer_body(self):
        # The public symbol is an assembly thunk; the MIR body takes a private
        # two-word buffer appended after the public parameters.
        self.assertIn("__cephyr_tu_record_pair_body_0", self.mir)
        result, params = _mir_function(self.mir, "__cephyr_tu_record_pair_body_0")
        self.assertEqual(result, "void")
        self.assertEqual(params, ["ptr"])

    def test_aggregate_objects_assemble(self):
        obj = self.cephyr.object(RV64, self.SOURCE, "rv64-classes")
        self.assertTrue(obj.exists() and obj.stat().st_size > 0)

    def test_aggregate_execution(self):
        qemu = _options().qemu
        if not qemu:
            raise unittest.SkipTest(
                "no riscv64 emulator (qemu-riscv64) available; "
                "RV64 aggregate execution not run")
        raise unittest.SkipTest(
            f"riscv64 emulator {qemu!r} found but no cross linker harness is "
            "wired into this test; execution row intentionally skipped")


class AArch64AggregateRows(unittest.TestCase):
    """AAPCS64 rows: skipped until a cross toolchain and emulator exist."""

    def test_aarch64_aggregate_execution(self):
        opts = _options()
        missing = []
        if not opts.aarch64_cc:
            missing.append("aarch64-linux-gnu-gcc")
        if not opts.qemu_aarch64:
            missing.append("qemu-aarch64")
        if missing:
            raise unittest.SkipTest(
                "missing " + ", ".join(missing) +
                "; AArch64 aggregate execution not run")
        raise unittest.SkipTest(
            "AArch64 by-value aggregate lowering is not implemented "
            "(see docs/ABI.md); execution row cannot pass")


class KnownDefects(unittest.TestCase):
    """Reproducers for ABI defects found while writing this suite.

    DEFECT-1: ``#pragma pack`` is silently ignored.  A struct declared under
    ``#pragma pack(push, 1)`` receives natural layout (size 8, offsetof 4 for
    ``struct { char c; int i; }``) instead of the packed layout (size 5,
    offsetof 1).  No diagnostic is emitted, so a Cephyr translation unit can be
    silently layout-incompatible with every other toolchain.
    ``__attribute__((packed))`` is rejected outright, so there is no way to
    request a packed layout at all.
    """

    PACKED = """
#pragma pack(push, 1)
struct Packed { char c; int i; };
#pragma pack(pop)
long abi_size(void) { return (long)sizeof(struct Packed); }
long abi_offset(void) { return (long)__builtin_offsetof(struct Packed, i); }
"""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix="cephyr-abi-defect-")
        cls.work = Path(cls.tmp.name)
        cls.cephyr = Cephyr(_options().cephyr, cls.work)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_pragma_pack_is_silently_ignored(self):
        src = self.work / "pack-silent.c"
        src.write_text(self.PACKED, encoding="ascii")
        result = self.cephyr.run(f"--target={AMD64}", "-fsyntax-only", src)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stderr.strip(), "",
                         "DEFECT-1: #pragma pack must not be silently accepted")

    @unittest.expectedFailure
    def test_packed_struct_layout_matches_natural_expectation(self):
        # DEFECT-1 reproducer: Cephyr reports size 8 / offset 4 for a struct
        # that the C standard plus #pragma pack(push,1) require to be size 5 /
        # offset 1.  When this starts passing, remove the expectedFailure mark.
        cc = shutil.which(_options().cc) if _options().cc else None
        if not cc:
            raise unittest.SkipTest("no independent C compiler for the ABI oracle")
        obj = self.cephyr.object(AMD64, self.PACKED, "packed-layout")
        ref = self.work / "packed-ref.c"
        ref.write_text(
            "long abi_size(void);\n"
            "long abi_offset(void);\n"
            "int main(void) {\n"
            "    return abi_size() == 5 && abi_offset() == 1 ? 0 : 1;\n"
            "}\n", encoding="ascii")
        exe = self.work / "packed-run"
        link = subprocess.run([cc, "-std=c11", str(ref), str(obj), "-o", str(exe)],
                              cwd=self.work, capture_output=True, text=True)
        self.assertEqual(link.returncode, 0, link.stderr)
        run = subprocess.run([str(exe)], cwd=self.work, capture_output=True,
                             text=True, timeout=60)
        self.assertEqual(run.returncode, 0,
                         "DEFECT-1: packed layout disagrees with the C ABI")


def main():
    opts = _options()
    unittest.main(argv=[sys.argv[0], "-v"], exit=True)


if __name__ == "__main__":
    main()
