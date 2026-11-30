#!/usr/bin/env python3
"""Driver-level verification of the data-driven MIR rewrite catalog.

Every assertion here is measured against the real `cephyr` driver using
`--emit-mir`, not against a model of it. Two things are checked:

  1. The catalog is *closed*: the reviewed identity allowlist in
     `mir/compile_catalog.py` is fully consumed by the existing
     `mir/*.mirpass` files, so a new rule cannot be added without editing
     that allowlist. This test fails loudly if that invariant changes.

  2. Which rules actually fire on C source, and which must not fire.
     A rule that is present in the catalog but unreachable from the real
     driver is *not* a working optimisation, so reachability is asserted
     explicitly rather than assumed.

Run:  python3 tests/test_mir_passes_new.py [--cephyr PATH]
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

CEPHYR_ROOT = Path(__file__).resolve().parents[1]
MIR = CEPHYR_ROOT / "mir"
DEFAULT_DRIVER = (
    CEPHYR_ROOT.parents[1] / "build" / "cephyr-profiles-make" / "cephyr"
)

ARITH = (
    "add", "sub", "mul", "and", "or", "xor",
    "shl", "lshr", "ashr", "eq", "slt", "ult",
    "div_s", "div_u", "rem_s", "rem_u",
)

DRIVER = None


def _run(source: str, opt: bool) -> list[str]:
    """Return the arithmetic opcodes emitted for `source`."""
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "t.c"
        path.write_text(source, encoding="utf-8")
        args = [str(DRIVER), "--emit-mir"]
        args.append("--mir-opt" if opt else "--no-mir-opt")
        args += ["-o", "-", str(path)]
        proc = subprocess.run(args, capture_output=True, text=True)
        if proc.returncode != 0:
            raise AssertionError(
                f"driver failed ({proc.returncode}): {proc.stderr.strip()}"
            )
        ops = []
        for line in proc.stdout.splitlines():
            head = line.split(" ", 1)[0]
            if head in ARITH:
                ops.append(head)
        return ops


def _program(expr: str) -> str:
    return f"long f(long x, long y) {{ return {expr}; }}\n"


def _ops(expr: str, opt: bool) -> list[str]:
    return _run(_program(expr), opt)


class CatalogClosure(unittest.TestCase):
    """The catalog cannot accept a new rule without an allowlist edit."""

    def test_catalog_compiles(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "mir_catalog.hpp"
            proc = subprocess.run(
                [sys.executable, str(MIR / "compile_catalog.py"),
                 "--catalog", str(MIR), "--output", str(out)],
                capture_output=True, text=True,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("rewrite_binary", out.read_text(encoding="utf-8"))

    def test_reviewed_allowlist_is_fully_consumed(self):
        """Every allowlisted (opcode, match) is already claimed by a pass.

        This is why `x - x -> 0`, `x & x -> x`, `x * 1 -> x`, `x | 0 -> x`
        and `x << 0 -> x` are all already present: there is no free slot.
        """
        sys.path.insert(0, str(MIR))
        try:
            import compile_catalog as cc
        finally:
            sys.path.pop(0)

        allowed = {
            (op, match)
            for op, table in cc.IDENTITIES.items()
            for match in table
        }
        used = set()
        for path in sorted(MIR.glob("*.mirpass")):
            for rule in json.loads(path.read_text(encoding="utf-8"))["rules"]:
                # BothConstants/Fold is a level-2 literal fold validated
                # separately by compile_catalog.py, not an IDENTITIES entry.
                if rule["match"] == "BothConstants":
                    continue
                used.add((rule["opcode"], rule["match"]))

        self.assertEqual(
            sorted(allowed - used), [],
            "allowlist has free slots; new rules are now possible",
        )
        self.assertEqual(
            sorted(used - allowed), [],
            "a pass declares an identity outside the reviewed allowlist",
        )


class RulesThatFire(unittest.TestCase):
    """Rules proven to rewrite the emitted MachineIR on the real driver."""

    def test_and_all_ones_fires(self):
        self.assertEqual(_ops("x & -1", opt=False), ["and"])
        self.assertEqual(_ops("x & -1", opt=True), [])

    def test_shl_zero_count_fires(self):
        self.assertEqual(_ops("x << 0", opt=False), ["shl"])
        self.assertEqual(_ops("x << 0", opt=True), [])

    def test_ashr_zero_count_fires(self):
        self.assertEqual(_ops("x >> 0", opt=False), ["ashr"])
        self.assertEqual(_ops("x >> 0", opt=True), [])

    def test_div_s_one_fires(self):
        self.assertEqual(_ops("x / 1", opt=False), ["div_s"])
        self.assertEqual(_ops("x / 1", opt=True), [])

    def test_rem_s_one_fires(self):
        self.assertEqual(_ops("x % 1", opt=False), ["rem_s"])
        self.assertEqual(_ops("x % 1", opt=True), [])


class RulesThatMustNotFire(unittest.TestCase):
    """Negative cases: distinct operands and non-identity constants."""

    def test_distinct_operands_are_not_folded(self):
        for expr, op in (("x - y", "sub"), ("x & y", "and"),
                         ("x | y", "or"), ("x ^ y", "xor")):
            with self.subTest(expr=expr):
                self.assertEqual(_ops(expr, opt=True), [op],
                                 f"{expr} must not be rewritten")

    def test_non_identity_shift_is_not_folded(self):
        self.assertEqual(_ops("x << 1", opt=True), ["shl"])
        self.assertEqual(_ops("x >> 1", opt=True), ["ashr"])

    def test_non_identity_divisor_is_not_folded(self):
        self.assertEqual(_ops("x / 3", opt=True), ["div_s"])
        self.assertEqual(_ops("x % 3", opt=True), ["rem_s"])


class SameOperandReachability(unittest.TestCase):
    """`SameOperands` rules are catalogued but unreachable from C source.

    The C frontend emits a distinct `load` per textual use of a variable and
    no CSE runs before the rewrite pass, so the two SSA operands of `x - x`
    are different nodes. `same_operands` is therefore false and the rule does
    not fire. This is recorded as measured behaviour, not as a passing
    optimisation: if a future CSE makes these reachable, this test fails and
    the finding should be upgraded.
    """

    def test_same_operand_rules_do_not_fire_from_c(self):
        for expr, op in (("x - x", "sub"), ("x & x", "and"),
                         ("x | x", "or"), ("x ^ x", "xor"),
                         ("x == x", "eq"), ("x < x", "slt")):
            with self.subTest(expr=expr):
                self.assertEqual(
                    _ops(expr, opt=True), [op],
                    f"{expr}: SameOperands rule unexpectedly became reachable",
                )


def main() -> int:
    global DRIVER
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cephyr", default=os.environ.get("CEPHYR_DRIVER",
                                                          str(DEFAULT_DRIVER)))
    args, rest = parser.parse_known_args()
    DRIVER = Path(args.cephyr)
    if not DRIVER.is_file():
        print(f"SKIP: driver not found at {DRIVER}", file=sys.stderr)
        return 77
    unittest.main(argv=[sys.argv[0], *rest], verbosity=2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
