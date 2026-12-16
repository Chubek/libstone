#!/usr/bin/env python3
"""Run the analysis-guarded QML pipeline through the real Cephyr driver.

The pipeline under test is data, not code:

  qml/NativeGuardedReduce.qpass   phase `guarded_reduce` + `guarded_check`
  qml/profiles/guarded.toml       orchestration of canonicalize,
                                  strength_reduce, guarded_reduce, guarded_check

Every assertion below is made against MachineIR printed by the built driver
(`--emit-mir`), so a passing run proves the rules reached the native QML
rewriter rather than a Python reference implementation.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile
import textwrap
import unittest


CEPHYR_ROOT = Path(__file__).resolve().parents[1]
QML = CEPHYR_ROOT / "qml"
QPASS = QML / "NativeGuardedReduce.qpass"
PROFILE = QML / "profiles" / "guarded.toml"
DEFAULT_CEPHYR = CEPHYR_ROOT.parents[1] / "build" / "cephyr-profiles-make" / "cephyr"

# `absorb_and`/`absorb_or` are exactly the sites `guarded_reduce` folds.
# `no_fact_and`/`no_fact_or` look similar but the known-bits analysis cannot
# prove the fact, so the rules must decline.  `identity` and `doubling` exercise
# the two pre-existing native phases the profile composes.
SOURCE = """
    unsigned long identity(unsigned long x) { return (x + 0UL) * 1UL; }
    unsigned long doubling(unsigned long x) { return x * 2UL; }
    unsigned long absorb_and(unsigned long y) { return (y | 255UL) & 255UL; }
    unsigned long absorb_or(unsigned long y) { return (y | 255UL) | 255UL; }
    unsigned long no_fact_and(unsigned long y) { return (y | 255UL) & 511UL; }
    unsigned long no_fact_or(unsigned long y, unsigned long z) { return y | z; }
"""


class QmlPipelineTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="cephyr-qml-pipeline-")
        self.addCleanup(scratch.cleanup)
        self.work = Path(scratch.name)
        self.env = dict(os.environ, XDG_CACHE_HOME=str(self.work / "cache"), LC_ALL="C")
        self.env.pop("CEPHYR_CONFIG", None)
        self.write("input.c", SOURCE)

    def write(self, name, text):
        path = self.work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(textwrap.dedent(text).lstrip("\n"), encoding="utf-8")
        return path

    def cli(self, *args, ok=True):
        result = subprocess.run(
            # Blackstone runs before --emit-mir and would fold the identity and
            # doubling fixtures itself, hiding whether the QML phases ran.
            [ARGS.cephyr, "--no-factir", "--no-blackstone", *args, "input.c"],
            cwd=self.work, env=self.env, capture_output=True, text=True,
            timeout=60, check=False,
        )
        self.assertEqual(result.returncode == 0, ok, result.stderr or result.stdout)
        return result

    def mir(self, *args):
        return self.cli("--emit-mir", "-o", "-", *args).stdout

    @staticmethod
    def body(mir, name):
        return mir.split(f"\nfunction {name} ", 1)[1].split("\nfunction ", 1)[0]

    def ops(self, mir, name):
        return re.findall(r"(?m)^(\w+) ", self.body(mir, name))

    # -- the phase is data, not a builtin ---------------------------------
    def test_phase_only_exists_when_its_rule_file_is_supplied(self):
        missing = self.cli("--emit-mir", "-o", "-", "--qml-pass=guarded_reduce", ok=False)
        self.assertIn("unknown native QML phase 'guarded_reduce'", missing.stderr)
        self.assertEqual(missing.stdout, "")
        # Supplying the file defines the phase and the driver accepts it.
        self.mir("--qml-pass=guarded_reduce", f"--qml-file={QPASS}")

    # -- the guarded rewrites fire through the driver ---------------------
    def test_guarded_reduce_folds_only_proved_sites(self):
        baseline = self.mir()
        selected = self.mir("--qml-pass=guarded_reduce", f"--qml-file={QPASS}")
        self.assertNotEqual(baseline, selected)
        # (y | 255) & 255  ->  255
        self.assertIn("and", self.ops(baseline, "absorb_and"))
        self.assertNotIn("and", self.ops(selected, "absorb_and"))
        self.assertRegex(self.body(selected, "absorb_and"), r"(?m)^ret \d+$")
        # (y | 255) | 255  ->  (y | 255)
        self.assertEqual(self.ops(baseline, "absorb_or").count("or"),
                         self.ops(selected, "absorb_or").count("or") + 1)
        # The analysis cannot prove these, so the rules must leave them alone.
        for name in ("no_fact_and", "no_fact_or"):
            with self.subTest(name=name):
                self.assertEqual(self.body(selected, name), self.body(baseline, name))

    # -- the orchestration profile composes existing passes ---------------
    def test_profile_composes_existing_and_guarded_passes(self):
        baseline = self.mir()
        composed = self.mir("--config", str(PROFILE), "--profile=guarded")
        # canonicalize: (x + 0) * 1 loses both the add and the multiply.
        self.assertIn("add", self.ops(baseline, "identity"))
        self.assertNotIn("add", self.ops(composed, "identity"))
        self.assertNotIn("mul", self.ops(composed, "identity"))
        # strength_reduce: x * 2 becomes add x x.
        self.assertIn("mul", self.ops(baseline, "doubling"))
        self.assertNotIn("mul", self.ops(composed, "doubling"))
        self.assertRegex(self.body(composed, "doubling"), r"(?m)^add \d+ (\d+) \1$")
        # guarded_reduce: the analysis-guarded fold, in the same pipeline.
        self.assertNotIn("and", self.ops(composed, "absorb_and"))
        # ... and the unproved sites are untouched by every phase.
        for name in ("no_fact_and", "no_fact_or"):
            with self.subTest(name=name):
                self.assertEqual(self.body(composed, name), self.body(baseline, name))

    def test_reduce_only_profile_omits_the_postcondition(self):
        composed = self.mir("--config", str(PROFILE), "--profile=reduce-only")
        self.assertNotIn("and", self.ops(composed, "absorb_and"))
        self.assertNotIn("mul", self.ops(composed, "doubling"))

    # -- the analysis requirement is enforced -----------------------------
    def test_postcondition_rejects_when_the_requirement_is_unmet(self):
        # guarded_check alone: the invariant it states is violated by the
        # provably-redundant sites guarded_reduce was supposed to remove.
        rejected = self.cli("--emit-mir", "-o", "-", "--qml-pass=guarded_check",
                            f"--qml-file={QPASS}", ok=False)
        self.assertIn("cephyr.qml.reject", rejected.stderr)
        self.assertIn("residual_masked_and", rejected.stderr)
        self.assertEqual(rejected.stdout, "")

    def test_postcondition_accepts_when_no_site_is_proved(self):
        self.write("input.c", """
            unsigned long unknown(unsigned long x, unsigned long y) { return x & y; }
            unsigned long wide(unsigned long y) { return (y | 255UL) & 511UL; }
        """)
        # The check only fails on sites the analysis actually proved, so a
        # module without such a site passes even without guarded_reduce.
        self.cli("--emit-mir", "-o", "-", "--qml-pass=guarded_check", f"--qml-file={QPASS}")

    def test_checked_pipeline_accepts_the_same_input(self):
        # guarded_reduce followed by guarded_check: the postcondition holds.
        self.cli("--emit-mir", "-o", "-", "--qml-pass=guarded_reduce",
                 "--qml-pass=guarded_check", f"--qml-file={QPASS}")

    def test_phase_fuel_cap_is_enforced(self):
        exhausted = self.cli("--emit-mir", "-o", "-", "--qml-pass=guarded_reduce",
                             f"--qml-file={QPASS}", "--qml-param=guarded_reduce.fuel=1",
                             ok=False)
        self.assertIn("fuel exhausted", exhausted.stderr)
        self.assertIn("guarded_reduce", exhausted.stderr)
        self.assertEqual(exhausted.stdout, "")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cephyr", nargs="?", default=str(DEFAULT_CEPHYR),
                        type=lambda value: str(Path(value).resolve()))
    ARGS, extra = parser.parse_known_args()
    if not Path(ARGS.cephyr).is_file():
        raise SystemExit(f"cephyr driver not found: {ARGS.cephyr}")
    unittest.main(argv=[__file__, *extra])
