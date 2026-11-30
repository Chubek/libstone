#!/usr/bin/env python3
"""Lock in Cephyr's actual vectorisation boundary.

Cephyr has no vectoriser and no SIMD code generation.  This test asserts the
*observed* behaviour of the built driver for vectorisation-related requests:

  * flags that are rejected,
  * optimisation levels that are accepted but enable no vectorisation,
  * C constructs that are rejected,
  * configuration/pass names that are rejected,
  * vectorisation pragmas that are silently ignored (a documented defect),
  * the absence of vector types/opcodes in emitted MIR and assembly.

See docs/VECTORIZATION.md for the evidence and the defect report.

Usage:
    python3 tests/test_vectorize_rejection.py [--cephyr PATH]

The driver path is resolved from --cephyr, $CEPHYR, or the default build
directory build/cephyr-profiles-make/cephyr at the repository root.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


HERE = Path(__file__).resolve().parent
CEPHYR_ROOT = HERE.parent
REPO_ROOT = CEPHYR_ROOT.parent.parent


def find_driver(explicit: str | None) -> Path:
    candidates = []
    if explicit:
        candidates.append(Path(explicit))
    if os.environ.get("CEPHYR"):
        candidates.append(Path(os.environ["CEPHYR"]))
    candidates.append(REPO_ROOT / "build" / "cephyr-profiles-make" / "cephyr")
    candidates.append(CEPHYR_ROOT / "build" / "cephyr")
    for candidate in candidates:
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate.resolve()
    raise SystemExit(
        "cannot find the cephyr driver; pass --cephyr PATH or set $CEPHYR\n"
        "tried: " + ", ".join(str(c) for c in candidates)
    )


class Driver:
    """Runs the driver in an isolated working directory."""

    def __init__(self, path: Path, work: Path) -> None:
        self.path = path
        self.work = work
        self.env = os.environ.copy()
        self.env.pop("CEPHYR_CONFIG", None)
        self.env["LC_ALL"] = "C"
        self.env["XDG_CACHE_HOME"] = str(work / "cache")

    def write(self, name: str, text: str) -> Path:
        target = self.work / name
        target.write_text(text, encoding="utf-8")
        return target

    def run(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [str(self.path), *args],
            cwd=self.work,
            env=self.env,
            capture_output=True,
            text=True,
        )

    def syntax(self, *args: str) -> subprocess.CompletedProcess[str]:
        return self.run(*args, "-fsyntax-only")


REDUCTION = (
    "int sum(int *a, int n) {\n"
    "    int s = 0;\n"
    "    for (int i = 0; i < n; i++) s += a[i];\n"
    "    return s;\n"
    "}\n"
)

# `x & -1` and `x << 0` survive as MIR `and`/`shl` nodes at -O0 and are folded
# away at every higher level.  Used to prove the levels are real, not aliases.
IDENTITIES = "int a(int x) { return x & -1; }\nint b(int x) { return x << 0; }\n"

OPT_LEVELS = ("-O0", "-O1", "-O2", "-O3", "-Os", "-Oz", "-Overify")

SIMD_MNEMONICS = ("xmm", "ymm", "zmm", "vaddps", "paddd", "movdqa")

# -Overify enables advisory analyses (Moonstone, when compiled in) that emit
# note[...] diagnostics.  Notes are not a vectorisation regression and are
# allowed; errors and warnings never are.
ADVISORY_LEVELS = ("-Overify",)
ERROR_LEVEL_MARKERS = ("error[", "warning[")


def mir_opcodes(text: str) -> set[str]:
    """First token of each instruction line in Archon MachineIR text."""
    return {line.split()[0] for line in text.splitlines() if line.strip()}


class VectorizeBoundary(unittest.TestCase):
    driver: Driver

    @classmethod
    def setUpClass(cls) -> None:
        cls._tmp = tempfile.TemporaryDirectory(prefix="cephyr-vectorize-")
        cls.driver = Driver(DRIVER, Path(cls._tmp.name))
        cls.driver.write("reduce.c", REDUCTION)
        cls.driver.write("identities.c", IDENTITIES)

    @classmethod
    def tearDownClass(cls) -> None:
        cls._tmp.cleanup()

    def assertRejectedOption(self, flag: str) -> None:
        result = self.driver.syntax(flag, "reduce.c")
        self.assertNotEqual(result.returncode, 0, f"{flag} was accepted")
        self.assertIn("error[cephyr.option]", result.stderr, f"{flag}: {result.stderr}")
        self.assertIn("unrecognized option", result.stderr, f"{flag}: {result.stderr}")

    def assertNoErrorOrWarning(self, stderr: str, context: str) -> None:
        """Advisory note[...] diagnostics are allowed; error/warning are not."""
        for line in stderr.splitlines():
            if not line.strip():
                continue
            for marker in ERROR_LEVEL_MARKERS:
                self.assertNotIn(
                    marker,
                    line,
                    f"{context}: unexpected {marker[:-1]} diagnostic: {line}",
                )

    # ------------------------------------------------------------------
    # 1. Optimisation levels are real, but none of them vectorises.
    # ------------------------------------------------------------------
    def test_optimisation_levels_are_accepted(self) -> None:
        for level in OPT_LEVELS:
            with self.subTest(level=level):
                result = self.driver.run("-S", level, "reduce.c", "-o", f"lvl{level}.s")
                self.assertEqual(result.returncode, 0, f"{level}: {result.stderr}")
                if level in ADVISORY_LEVELS:
                    # A Moonstone-enabled build emits advisory notes here.
                    self.assertNoErrorOrWarning(result.stderr, level)
                else:
                    self.assertEqual(result.stderr, "", f"{level}: unexpected diagnostic")

    def test_Overify_diagnostics_are_advisory_only(self) -> None:
        """-Overify may print notes, but never errors/warnings, and never
        vector code, on both -S and --emit-mir paths."""
        assembly = self.driver.run("-S", "-Overify", "reduce.c", "-o", "overify.s")
        self.assertEqual(assembly.returncode, 0, assembly.stderr)
        self.assertNoErrorOrWarning(assembly.stderr, "-Overify -S")
        text = (self.driver.work / "overify.s").read_text(encoding="utf-8").lower()
        for mnemonic in SIMD_MNEMONICS:
            self.assertNotIn(mnemonic, text, f"-Overify -S: contains {mnemonic}")

        mir = self.driver.run("--emit-mir", "-Overify", "reduce.c", "-o", "-")
        self.assertEqual(mir.returncode, 0, mir.stderr)
        self.assertNoErrorOrWarning(mir.stderr, "-Overify --emit-mir")
        self.assertIn("archon-mir 1", mir.stdout)
        for token in ("vector", "simd", "<4 x", "<8 x"):
            self.assertNotIn(token, mir.stdout.lower(), f"-Overify MIR contains {token!r}")

    def test_optimisation_levels_do_not_vectorise(self) -> None:
        """Accepted -O levels must not introduce vector types or SIMD code."""
        for level in OPT_LEVELS:
            with self.subTest(level=level):
                assembly = self.driver.run("-S", level, "reduce.c", "-o", f"vec{level}.s")
                self.assertEqual(assembly.returncode, 0, assembly.stderr)
                text = (self.driver.work / f"vec{level}.s").read_text(encoding="utf-8").lower()
                for mnemonic in SIMD_MNEMONICS:
                    self.assertNotIn(
                        mnemonic, text, f"{level}: assembly unexpectedly contains {mnemonic}"
                    )

                mir = self.driver.run("--emit-mir", level, "reduce.c", "-o", "-")
                self.assertEqual(mir.returncode, 0, mir.stderr)
                self.assertIn("archon-mir 1", mir.stdout)
                for token in ("vector", "simd", "<4 x", "<8 x"):
                    self.assertNotIn(
                        token, mir.stdout.lower(), f"{level}: MIR unexpectedly contains {token!r}"
                    )
                for line in mir.stdout.splitlines():
                    if line.startswith("types "):
                        kinds = set(line.split()[1:])
                        self.assertTrue(
                            kinds <= {"i64", "ptr", "f32", "f64", "f80", "f128", "void"},
                            f"{level}: non-scalar MIR type present: {kinds}",
                        )
                        break
                else:
                    self.fail(f"{level}: emitted MIR has no type table")

    def test_optimisation_levels_select_real_pass_bundles(self) -> None:
        """-O0 keeps `and`/`shl` nodes; every higher level folds them away."""
        base = self.driver.run("--emit-mir", "-O0", "identities.c", "-o", "-")
        self.assertEqual(base.returncode, 0, base.stderr)
        self.assertTrue(
            {"and", "shl"} <= mir_opcodes(base.stdout),
            "-O0 must keep the and/shl nodes",
        )
        for level in OPT_LEVELS[1:]:
            with self.subTest(level=level):
                result = self.driver.run("--emit-mir", level, "identities.c", "-o", "-")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertFalse(
                    {"and", "shl"} & mir_opcodes(result.stdout),
                    f"{level} must fold and/shl (level is not a no-op)",
                )

    def test_unimplemented_optimisation_profiles_are_rejected(self) -> None:
        for flag in ("-Olearn", "-Osuper", "-Ocustom"):
            with self.subTest(flag=flag):
                result = self.driver.syntax(flag, "reduce.c")
                self.assertNotEqual(result.returncode, 0, f"{flag} was accepted")
                self.assertIn("error[cephyr.option]", result.stderr)
                self.assertIn("is not implemented", result.stderr)

    def test_unknown_optimisation_levels_are_rejected(self) -> None:
        for flag in ("-O", "-Ofast", "-O4", "-O9", "-Og"):
            with self.subTest(flag=flag):
                self.assertRejectedOption(flag)

    # ------------------------------------------------------------------
    # 2. Vectorisation flags are rejected, never silently accepted.
    # ------------------------------------------------------------------
    def test_vectorisation_flags_are_rejected(self) -> None:
        for flag in (
            "-ftree-vectorize",
            "-fno-tree-vectorize",
            "-ftree-slp-vectorize",
            "-fvectorize",
            "-fno-vectorize",
            "-fvectorize-loops",
            "-fvect-cost-model=dynamic",
            "-fopt-info-vec",
            "-Rpass=loop-vectorize",
            "-fsave-optimization-record",
        ):
            with self.subTest(flag=flag):
                self.assertRejectedOption(flag)

    def test_target_isa_flags_are_rejected(self) -> None:
        for flag in (
            "-march=native",
            "-march=x86-64-v3",
            "-msse2",
            "-mavx2",
            "-mfpu=neon",
        ):
            with self.subTest(flag=flag):
                self.assertRejectedOption(flag)

    def test_riscv_isa_flags_are_rejected_even_for_riscv_target(self) -> None:
        for flag in ("-march=rv64im", "-mabi=lp64", "-mno-relax"):
            with self.subTest(flag=flag):
                result = self.driver.syntax("--target=riscv64-linux-gnu", flag, "reduce.c")
                self.assertNotEqual(result.returncode, 0, f"{flag} was accepted")
                self.assertIn("unrecognized option", result.stderr)

    def test_openmp_flags_are_rejected(self) -> None:
        self.assertRejectedOption("-fopenmp")
        self.assertRejectedOption("-funsafe-math-optimizations")
        self.assertRejectedOption("-ffast-math")

    # ------------------------------------------------------------------
    # 3. C constructs that imply SIMD are rejected with a stable diagnostic.
    # ------------------------------------------------------------------
    def test_vector_type_attributes_are_rejected(self) -> None:
        cases = {
            "vector_size": "typedef int v4si __attribute__((vector_size(16)));\n"
                            "int f(v4si a) { return a[0]; }\n",
            "ext_vector_type": "typedef int v4si __attribute__((ext_vector_type(4)));\n"
                               "int f(void) { return 0; }\n",
            "aligned": "int a[4] __attribute__((aligned(16)));\n"
                       "int f(void) { return a[0]; }\n",
        }
        for name, text in cases.items():
            with self.subTest(construct=name):
                path = self.driver.write(f"attr_{name}.c", text)
                result = self.driver.syntax(str(path))
                self.assertNotEqual(result.returncode, 0, f"{name} was accepted")
                self.assertIn("error[cephyr.parse]", result.stderr)
                self.assertIn("extensions are unsupported", result.stderr)

    def test_target_attribute_is_rejected(self) -> None:
        path = self.driver.write(
            "attr_target.c", '__attribute__((target("avx2"))) int f(void) { return 0; }\n'
        )
        result = self.driver.syntax(str(path))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.parse]", result.stderr)
        self.assertIn("declaration extensions are unsupported", result.stderr)

    def test_simd_intrinsic_headers_are_missing(self) -> None:
        for header in ("immintrin.h", "arm_neon.h", "omp.h"):
            with self.subTest(header=header):
                path = self.driver.write(f"hdr_{header}.c", f"#include <{header}>\nint f(void) {{ return 0; }}\n")
                result = self.driver.syntax(str(path))
                self.assertNotEqual(result.returncode, 0, f"{header} was found")
                self.assertIn("cephyr.preprocessor.error", result.stderr)
                self.assertIn("not found", result.stderr)

    def test_simd_builtins_are_undeclared(self) -> None:
        for name, text in {
            "ia32": "int f(void) { return __builtin_ia32_vec_ext_v4si(0, 0); }\n",
            "assume_aligned": "int f(int *p) { int *q = __builtin_assume_aligned(p, 16); return q[0]; }\n",
        }.items():
            with self.subTest(builtin=name):
                path = self.driver.write(f"builtin_{name}.c", text)
                result = self.driver.syntax(str(path))
                self.assertNotEqual(result.returncode, 0, f"{name} was accepted")
                self.assertIn("error[cephyr.semantic]", result.stderr)
                self.assertIn("not a declared function", result.stderr)

    def test_inline_simd_assembly_is_rejected(self) -> None:
        path = self.driver.write(
            "inline_asm.c",
            'int f(void) { __asm__("vaddps %ymm0,%ymm1,%ymm2"); return 0; }\n',
        )
        result = self.driver.syntax(str(path))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.semantic]", result.stderr)

    # ------------------------------------------------------------------
    # 4. Configuration and pass selection reject vectorisation names.
    # ------------------------------------------------------------------
    def test_mir_pass_named_vectorize_is_rejected(self) -> None:
        self.driver.write("mir_vec.toml", '[mir]\npasses = ["vectorize"]\n')
        result = self.driver.run("--config", "mir_vec.toml", "--emit-mir", "reduce.c", "-o", "-")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.config.pass]", result.stderr)
        self.assertIn("unknown mir pass 'vectorize'", result.stderr)

    def test_qml_phase_named_vectorize_is_rejected(self) -> None:
        result = self.driver.run("--emit-mir", "--qml-pass=vectorize", "reduce.c", "-o", "-")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.qml.config]", result.stderr)
        self.assertIn("unknown native QML phase 'vectorize'", result.stderr)

    def test_profile_pass_named_vectorize_is_rejected(self) -> None:
        self.driver.write("profile_vec.toml", '[profiles.simd]\npasses = ["vectorize"]\n')
        result = self.driver.run(
            "--config", "profile_vec.toml", "--profile", "simd", "--emit-mir", "reduce.c", "-o", "-"
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.qml.config]", result.stderr)

    def test_unknown_toml_table_is_rejected(self) -> None:
        self.driver.write("vec_table.toml", "[vectorize]\nenabled = true\n")
        result = self.driver.syntax("--config", "vec_table.toml", "reduce.c")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.config.unknown-key]", result.stderr)

    def test_pragma_cephyr_vectorize_is_rejected(self) -> None:
        path = self.driver.write(
            "pragma_cephyr.c", "#pragma cephyr vectorize\nint f(void) { return 0; }\n"
        )
        result = self.driver.syntax(str(path))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error[cephyr.sdk.directive]", result.stderr)
        self.assertIn("unknown Cephyr directive 'vectorize'", result.stderr)

    # ------------------------------------------------------------------
    # 5. DEFECT: vectorisation pragmas are silently accepted and ignored.
    #
    # This test asserts the *current* behaviour so the defect cannot be
    # mistaken for support.  If the driver ever gains a diagnostic here,
    # this test must be updated to expect it.
    # ------------------------------------------------------------------
    def test_vectorisation_pragmas_are_silently_ignored(self) -> None:
        pragmas = {
            "omp_simd": "#pragma omp simd",
            "omp_parallel_for": "#pragma omp parallel for reduction(+:s)",
            "gcc_ivdep": "#pragma GCC ivdep",
            "gcc_optimize": '#pragma GCC optimize("O3","tree-vectorize")',
            "gcc_target": '#pragma GCC target("avx2")',
            "clang_loop": "#pragma clang loop vectorize(enable)",
        }
        baseline = self.driver.run("-S", "reduce.c", "-o", "baseline.s")
        self.assertEqual(baseline.returncode, 0, baseline.stderr)
        baseline_bytes = (self.driver.work / "baseline.s").read_bytes()

        for name, pragma in pragmas.items():
            with self.subTest(pragma=name):
                source = (
                    "int sum(int *a, int n) {\n"
                    "    int s = 0;\n"
                    f"{pragma}\n"
                    "    for (int i = 0; i < n; i++) s += a[i];\n"
                    "    return s;\n"
                    "}\n"
                )
                path = self.driver.write(f"pragma_{name}.c", source)
                # Strict settings must not turn the silent drop into a diagnostic.
                result = self.driver.syntax(
                    "-Wall", "-Wextra", "-pedantic", "-Werror", str(path)
                )
                self.assertEqual(
                    result.returncode,
                    0,
                    f"{name}: pragma is no longer silently ignored: {result.stderr}",
                )
                self.assertEqual(result.stderr, "", f"{name}: unexpected diagnostic")
                assembly = self.driver.run("-S", str(path), "-o", f"{name}.s")
                self.assertEqual(assembly.returncode, 0, assembly.stderr)
                self.assertEqual(
                    (self.driver.work / f"{name}.s").read_bytes(),
                    baseline_bytes,
                    f"{name}: pragma changed code generation (unexpected)",
                )

    def test_pragma_operator_is_silently_ignored(self) -> None:
        path = self.driver.write(
            "pragma_operator.c",
            "int f(int *a, int n) {\n"
            "    int s = 0;\n"
            '    _Pragma("omp simd")\n'
            "    for (int i = 0; i < n; i++) s += a[i];\n"
            "    return s;\n"
            "}\n",
        )
        result = self.driver.syntax(str(path))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, "")

    # ------------------------------------------------------------------
    # 6. No vector types or SIMD instructions reach MIR or assembly.
    # ------------------------------------------------------------------
    def test_emitted_mir_has_no_vector_types(self) -> None:
        result = self.driver.run("--emit-mir", "reduce.c", "-o", "-")
        self.assertEqual(result.returncode, 0, result.stderr)
        mir = result.stdout
        self.assertIn("archon-mir 1", mir)
        for token in ("vector", "vec", "simd", "<4 x", "<8 x"):
            self.assertNotIn(token, mir.lower(), f"MIR unexpectedly contains {token!r}")
        # The declared type table must be scalar only.
        for line in mir.splitlines():
            if line.startswith("types "):
                kinds = set(line.split()[1:])
                self.assertTrue(
                    kinds <= {"i64", "ptr", "f32", "f64", "f80", "f128", "void"},
                    f"non-scalar MIR type present: {kinds}",
                )
                break
        else:
            self.fail("emitted MIR has no type table")

    def test_assembly_has_no_simd_mnemonics(self) -> None:
        result = self.driver.run("-S", "reduce.c", "-o", "reduce.s")
        self.assertEqual(result.returncode, 0, result.stderr)
        assembly = (self.driver.work / "reduce.s").read_text(encoding="utf-8").lower()
        for mnemonic in ("xmm", "ymm", "zmm", "vaddps", "paddd", "movdqa", "ldp", "stp"):
            self.assertNotIn(mnemonic, assembly, f"assembly unexpectedly contains {mnemonic}")

    def test_mir_profile_declares_no_vector_opcode_or_type(self) -> None:
        """The MIR profile is the authoritative opcode/type list."""
        profile = CEPHYR_ROOT / "MIR.acsem"
        if not profile.is_file():
            self.skipTest(f"{profile} not present")
        text = profile.read_text(encoding="utf-8").lower()
        for token in ("vector", "simd", "shuffle", "gather", "scatter", "mask"):
            self.assertNotIn(token, text, f"MIR.acsem unexpectedly mentions {token!r}")

    # ------------------------------------------------------------------
    # 7. `restrict` parses but nothing consumes it (no dependence analysis).
    # ------------------------------------------------------------------
    def test_restrict_is_accepted_but_has_no_observable_effect(self) -> None:
        plain = self.driver.write(
            "restrict_plain.c",
            "int f(int *a, int *b, int n) {\n"
            "    for (int i = 0; i < n; i++) a[i] = b[i] + 1;\n"
            "    return 0;\n"
            "}\n",
        )
        restrict = self.driver.write(
            "restrict_qualified.c",
            "int f(int *restrict a, int *restrict b, int n) {\n"
            "    for (int i = 0; i < n; i++) a[i] = b[i] + 1;\n"
            "    return 0;\n"
            "}\n",
        )
        ok = self.driver.syntax(str(restrict))
        self.assertEqual(ok.returncode, 0, ok.stderr)
        self.assertEqual(ok.stderr, "")
        first = self.driver.run("-S", str(plain), "-o", "r_plain.s")
        second = self.driver.run("-S", str(restrict), "-o", "r_restrict.s")
        self.assertEqual(first.returncode, 0, first.stderr)
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual(
            (self.driver.work / "r_plain.s").read_bytes(),
            (self.driver.work / "r_restrict.s").read_bytes(),
            "restrict must not change code generation (no dependence analysis exists)",
        )


def main() -> int:
    global DRIVER
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cephyr", help="path to the cephyr driver")
    args, remaining = parser.parse_known_args()
    DRIVER = find_driver(args.cephyr)
    unittest.main(argv=[sys.argv[0], *remaining], verbosity=2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
