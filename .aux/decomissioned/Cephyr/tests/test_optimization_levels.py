#!/usr/bin/env python3
"""Verify the -O level contract of the Cephyr driver.

The levels map onto pass bundles that exist today. This test pins the mapping
so a future change cannot silently make a level inert or change its meaning.
"""

import argparse
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ARGS = None

SOURCE = """
long and_all_ones(long x) { return x & -1L; }
long shl_zero(long x) { return x << 0; }
long plain_add(long x, long y) { return x + y; }
"""


def run(*args, stdin=None):
    return subprocess.run(
        [ARGS.cephyr, *args],
        input=stdin,
        capture_output=True,
        text=True,
        timeout=60,
        env=dict(os.environ, LC_ALL="C", XDG_CACHE_HOME=str(ARGS.work / "cache")),
    )


class OptimizationLevels(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = ARGS.work / "levels.c"
        cls.source.write_text(SOURCE, encoding="utf-8")

    def mir(self, level):
        result = run("--emit-mir", "-o", "-", level, str(self.source))
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def test_all_documented_levels_are_accepted(self):
        for level in ("-O0", "-O1", "-O2", "-O3", "-Os", "-Oz", "-Overify"):
            with self.subTest(level=level):
                result = run("-fsyntax-only", level, str(self.source))
                self.assertEqual(result.returncode, 0, result.stderr)
                # -Overify enables the advisory Moonstone analysis in builds
                # that contain it, which emits notes. No level may emit an
                # error or a warning-level diagnostic for this input.
                self.assertNotIn("error[", result.stderr)
                self.assertNotIn("warning[", result.stderr)

    @staticmethod
    def opcodes(text):
        return {line.split()[0] for line in text.splitlines() if line.strip()}

    def test_o0_keeps_redundant_operations(self):
        ops = self.opcodes(self.mir("-O0"))
        self.assertIn("and", ops)
        self.assertIn("shl", ops)

    def test_o1_and_above_remove_redundant_operations(self):
        for level in ("-O1", "-O2", "-O3", "-Os", "-Oz", "-Overify"):
            with self.subTest(level=level):
                ops = self.opcodes(self.mir(level))
                self.assertNotIn("and", ops)
                self.assertNotIn("shl", ops)

    def test_o2_matches_o1_for_this_input(self):
        self.assertEqual(self.mir("-O1"), self.mir("-O2"))

    def test_explicit_mir_switch_overrides_level(self):
        self.assertNotIn("and", self.opcodes(self.mir("-O2")))
        text = run("--emit-mir", "-o", "-", "-O2", "--no-mir-opt",
                   str(self.source)).stdout
        self.assertIn("and", self.opcodes(text))

    def test_unimplemented_profiles_are_rejected(self):
        for level in ("-Olearn", "-Osuper", "-Ocustom"):
            with self.subTest(level=level):
                result = run("-fsyntax-only", level, str(self.source))
                self.assertEqual(result.returncode, 1)
                self.assertIn("is not implemented", result.stderr)
                self.assertIn("-Overify", result.stderr)

    def test_unknown_level_is_unrecognized(self):
        for level in ("-Ofast", "-Og", "-O4"):
            with self.subTest(level=level):
                result = run("-fsyntax-only", level, str(self.source))
                self.assertEqual(result.returncode, 1)
                self.assertIn("unrecognized option", result.stderr)

    def test_help_documents_levels(self):
        result = run("--help")
        self.assertEqual(result.returncode, 0, result.stderr)
        for level in ("-O0", "-O1", "-O2, -O3", "-Os, -Oz", "-Overify"):
            self.assertIn(level, result.stdout)


def main():
    global ARGS
    parser = argparse.ArgumentParser()
    parser.add_argument("cephyr", nargs="?")
    parser.add_argument("--cephyr", dest="cephyr_opt")
    args = parser.parse_args()
    args.cephyr = args.cephyr_opt or args.cephyr
    if not args.cephyr:
        parser.error("the driver path is required")
    scratch = tempfile.TemporaryDirectory(prefix="cephyr-olevels-")
    args.work = Path(scratch.name)
    ARGS = args
    try:
        program = unittest.main(argv=[sys.argv[0]], exit=False, verbosity=1)
    finally:
        scratch.cleanup()
    return 0 if program.result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
