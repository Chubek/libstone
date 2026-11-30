#!/usr/bin/env python3
"""Assert the driver's real behaviour for profiling and cost-model flags.

This test encodes the boundary documented in ``docs/PROFILING.md``:

* ``-fprofile-generate`` / ``-fprofile-use`` and every other PGO, coverage or
  cost-model spelling is rejected with ``cephyr.option`` and produces no
  artifact;
* ``--moonstone-profile`` is the only profiling facility: it is rejected for
  standard output in every build, rejected entirely when the build lacks
  Moonstone Prolific, and accepted (writing a side-car report) when Prolific is
  present. The tests probe the driver so both configurations are covered;
* ``--profile`` is a compilation profile, not profiling, and its one silent
  acceptance case is pinned so a future change is noticed;
* ``-O0``..``-Oz``/``-Overify`` are accepted and map to real pass bundles,
  while ``-Olearn``/``-Osuper``/``-Ocustom`` are rejected as not implemented;
* accepted-but-inert flags (``-Wall``, ``-Wextra``, ``-pedantic``) are asserted
  to be inert rather than silently doing work.

Nothing here asserts a feature that is not implemented.
"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import textwrap
import unittest


SOURCE = "int main(void) { return 0; }\n"

# Flags that a GCC/Clang-style driver would accept for PGO or coverage. Cephyr
# rejects all of them: there is no instrumentation pass, no counter runtime and
# no profile reader.
PGO_FLAGS = [
    "-fprofile-generate",
    "-fprofile-generate=/tmp/cephyr-pgo",
    "-fprofile-use",
    "-fprofile-use=/tmp/cephyr-pgo/default.profdata",
    "-fprofile-arcs",
    "-ftest-coverage",
    "--coverage",
    "-pg",
    "-fprofile-correction",
    "-fbranch-probabilities",
    "-fauto-profile",
    "-fauto-profile=/tmp/cephyr-pgo/default.profdata",
]

# No cost model is wired into the driver.
COST_FLAGS = [
    "--cost-model",
    "--cost-model=latency",
    "-fcost-model",
    "--emit-costs",
    "--mca",
    "--mca=x86-64",
]

# Recognised but inert (src/main.cpp:483-485). -O0 is NOT here: it selects the
# -O0 pass bundle.
INERT_FLAGS = ["-Wall", "-Wextra", "-pedantic"]

# Accepted optimisation levels (src/main.cpp:487-489). They map to real pass
# bundles at src/main.cpp:708-721.
ACCEPTED_OPT_LEVELS = ["-O0", "-O1", "-O2", "-O3", "-Os", "-Oz", "-Overify"]

# Recognised and rejected explicitly because the machinery does not exist
# (learned cost models, bounded synthesis, user pipelines): src/main.cpp:490-497.
UNIMPLEMENTED_OPT_PROFILES = ["-Olearn", "-Osuper", "-Ocustom"]

# Not recognised at all.
REJECTED_OPT_LEVELS = ["-O", "-Og", "-Ofast", "-flto", "-O4", "-O9"]

# MIR fixture whose `and` node survives -O0 and is folded at -O1 and above.
FOLD_SOURCE = textwrap.dedent("""\
    unsigned long f(unsigned long x) { return x & -1UL; }
    unsigned long g(unsigned long x) { return x << 0; }
""")

ARTIFACT_SUFFIXES = (".gcda", ".gcno", ".profdata", ".profraw", ".gcov", ".d")

# Moonstone Prolific is an optional build feature. ``--moonstone-profile`` is
# rejected either way for standard output, but the reason differs, so the
# Prolific tests probe the driver once and branch on the answer.
NO_PROLIFIC_MESSAGE = "Cephyr was built without Prolific profiling support"
STDOUT_MESSAGE = "profiling requires a file, not standard output"


def default_driver() -> Path:
    """Locate the baseline driver without guessing a build layout blindly."""
    env = os.environ.get("CEPHYR")
    if env:
        return Path(env)
    here = Path(__file__).resolve()
    # cornerstone/Cephyr/tests/test_profile_flags.py -> repository root
    repo = here.parents[3]
    return repo / "build" / "cephyr-profiles-make" / "cephyr"


class ProfileFlagTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cephyr = ARGS.cephyr.resolve()
        if not (cls.cephyr.is_file() and os.access(cls.cephyr, os.X_OK)):
            raise unittest.SkipTest(f"driver not found or not executable: {cls.cephyr}")
        version = subprocess.run([str(cls.cephyr), "--version"],
                                 capture_output=True, text=True, timeout=60)
        if version.returncode != 0:
            raise unittest.SkipTest(f"driver --version failed: {version.stderr}")
        cls.version = version.stdout.strip()
        cls.prolific = cls._probe_prolific()

    @classmethod
    def _probe_prolific(cls) -> bool:
        """Detect whether this driver was built with Moonstone Prolific.

        ``--moonstone-profile=-`` is rejected in every build, so its diagnostic
        is a safe, side-effect-free probe: a build without Prolific reports
        ``Cephyr was built without Prolific profiling support``; a build with
        Prolific reports only the standard-output restriction.
        """
        with tempfile.TemporaryDirectory(prefix="cephyr-prolific-probe-") as directory:
            source = Path(directory) / "probe.c"
            source.write_text(SOURCE, encoding="ascii")
            env = dict(os.environ, LC_ALL="C",
                       XDG_CACHE_HOME=str(Path(directory) / "cache"))
            env.pop("CEPHYR_CONFIG", None)
            result = subprocess.run(
                [str(cls.cephyr), "--moonstone-profile=-", "-fsyntax-only", str(source)],
                cwd=directory, env=env, capture_output=True, text=True, timeout=120,
            )
        if result.returncode != 1:
            raise AssertionError(
                "--moonstone-profile=- must be rejected; got exit "
                f"{result.returncode}\nstdout={result.stdout!r}\nstderr={result.stderr!r}")
        if STDOUT_MESSAGE not in result.stderr:
            raise AssertionError(
                "--moonstone-profile=- must report the standard-output restriction: "
                f"{result.stderr!r}")
        return NO_PROLIFIC_MESSAGE not in result.stderr

    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="cephyr-profile-flags-")
        self.addCleanup(scratch.cleanup)
        self.work = Path(scratch.name)
        self.source = self.work / "input.c"
        self.source.write_text(SOURCE, encoding="ascii")
        self.env = dict(os.environ, LC_ALL="C",
                        XDG_CACHE_HOME=str(self.work / "cache"))
        self.env.pop("CEPHYR_CONFIG", None)

    def run_driver(self, *args, cwd=None):
        return subprocess.run(
            [str(self.cephyr), *args],
            cwd=cwd or self.work, env=self.env,
            capture_output=True, text=True, timeout=120,
        )

    def assert_unrecognized(self, flag, *extra):
        result = self.run_driver(flag, *extra, "-fsyntax-only", "input.c")
        self.assertEqual(result.returncode, 1,
                         f"{flag}: expected exit 1, got {result.returncode}\n"
                         f"stdout={result.stdout!r}\nstderr={result.stderr!r}")
        self.assertIn(f"unrecognized option '{flag}'", result.stderr,
                      f"{flag}: missing cephyr.option diagnostic\n{result.stderr}")
        self.assertIn("error[cephyr.option]", result.stderr, result.stderr)
        # A rejected option must not have produced any compiler output.
        self.assertEqual(result.stdout, "", f"{flag}: unexpected stdout")
        return result

    def assert_no_artifacts(self):
        produced = [p.name for p in self.work.rglob("*")
                    if p.is_file() and p.name != "input.c"
                    and p.suffix in ARTIFACT_SUFFIXES]
        self.assertEqual(produced, [], f"unexpected profile artifacts: {produced}")

    # -- PGO / coverage -------------------------------------------------

    def test_pgo_and_coverage_flags_are_rejected(self):
        for flag in PGO_FLAGS:
            with self.subTest(flag=flag):
                self.assert_unrecognized(flag)
        self.assert_no_artifacts()

    def test_pgo_flags_rejected_at_every_stage(self):
        # Rejection happens during option parsing, before the input is read, so
        # it is independent of the compilation stage.
        for stage in (["-fsyntax-only"], ["-S", "-o", "out.s"], ["-c", "-o", "out.o"],
                      ["--emit-mir", "-o", "-"]):
            with self.subTest(stage=stage[0]):
                result = self.run_driver("-fprofile-generate", *stage, "input.c")
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn("unrecognized option '-fprofile-generate'", result.stderr)
        self.assertFalse((self.work / "out.s").exists())
        self.assertFalse((self.work / "out.o").exists())

    def test_profile_use_path_operand_is_not_consumed(self):
        # `-fprofile-use=PATH` is one token; PATH never reaches the filesystem.
        missing = self.work / "does-not-exist.profdata"
        result = self.assert_unrecognized(f"-fprofile-use={missing}")
        self.assertIn(f"-fprofile-use={missing}", result.stderr)
        # And the separate-argument spelling leaves the path as a stray input.
        stray = self.work / "stray.profdata"
        result = self.run_driver("-fprofile-use", str(stray), "-fsyntax-only", "input.c")
        self.assertEqual(result.returncode, 1)
        self.assertIn("unrecognized option '-fprofile-use'", result.stderr)
        # Warnings are suppressed once an error exists, so the stray input is
        # not reported here; the important part is that it was never opened.
        self.assertFalse(stray.exists())

    def test_pgo_flag_is_not_rescued_by_help(self):
        result = self.run_driver("-fprofile-generate", "--help")
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("unrecognized option '-fprofile-generate'", result.stderr)

    # -- cost model -----------------------------------------------------

    def test_cost_model_flags_are_rejected(self):
        for flag in COST_FLAGS:
            with self.subTest(flag=flag):
                self.assert_unrecognized(flag)

    # -- optimisation levels --------------------------------------------

    def test_inert_optimisation_flags_are_accepted(self):
        baseline = self.run_driver("-fsyntax-only", "input.c")
        self.assertEqual(baseline.returncode, 0, baseline.stderr)
        self.assertEqual(baseline.stdout, "")
        for flag in INERT_FLAGS:
            with self.subTest(flag=flag):
                result = self.run_driver(flag, "-fsyntax-only", "input.c")
                self.assertEqual(result.returncode, 0,
                                 f"{flag} should be accepted and inert: {result.stderr}")
                self.assertEqual(result.stdout, baseline.stdout)
                self.assertEqual(result.stderr, baseline.stderr)

    def test_accepted_optimisation_levels(self):
        for flag in ACCEPTED_OPT_LEVELS:
            with self.subTest(flag=flag):
                result = self.run_driver(flag, "-fsyntax-only", "input.c")
                self.assertEqual(result.returncode, 0,
                                 f"{flag} must be accepted: {result.stderr}")

    def mir_text(self, *args):
        result = self.run_driver("--emit-mir", "-o", "-", *args, "fold.c")
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def assert_folded(self, mir, folded, label):
        # `and`/`shl` are printed as `and <dst> <lhs> <rhs>` with no trailing
        # space, so match the mnemonic at the start of a line.
        has_and = any(line.startswith("and ") for line in mir.splitlines())
        has_shl = any(line.startswith("shl ") for line in mir.splitlines())
        if folded:
            self.assertFalse(has_and, f"{label}: `and` should be folded\n{mir}")
            self.assertFalse(has_shl, f"{label}: `shl` should be folded\n{mir}")
        else:
            self.assertTrue(has_and, f"{label}: `and` should survive\n{mir}")
            self.assertTrue(has_shl, f"{label}: `shl` should survive\n{mir}")

    def test_optimisation_levels_select_real_pass_bundles(self):
        """-O0 keeps the MIR nodes; -O1 and above fold them.

        This is the observable contract of the -O mapping: -O0 disables the MIR
        and Blackstone bundles, every other accepted level enables them.
        """
        (self.work / "fold.c").write_text(FOLD_SOURCE, encoding="ascii")
        self.assert_folded(self.mir_text("-O0"), folded=False, label="-O0")
        for level in ("-O1", "-O2", "-O3", "-Os", "-Oz", "-Overify"):
            with self.subTest(level=level):
                self.assert_folded(self.mir_text(level), folded=True, label=level)

    def test_o0_differs_from_the_default_bundle(self):
        # The default configuration runs Blackstone; -O0 turns it off, so the
        # two invocations must not produce identical MIR for a copy chain.
        (self.work / "copy.c").write_text(
            "unsigned long h(unsigned long x) { unsigned long y = x; return y; }\n",
            encoding="ascii")
        default = self.run_driver("--emit-mir", "-o", "-", "copy.c")
        zero = self.run_driver("-O0", "--emit-mir", "-o", "-", "copy.c")
        self.assertEqual(default.returncode, 0, default.stderr)
        self.assertEqual(zero.returncode, 0, zero.stderr)
        self.assertNotEqual(default.stdout, zero.stdout,
                            "-O0 must disable the default Blackstone bundle")

    def test_explicit_pass_toggles_override_the_level(self):
        (self.work / "fold.c").write_text(FOLD_SOURCE, encoding="ascii")
        self.assert_folded(self.mir_text("-O0", "--mir-opt"), folded=True,
                           label="-O0 --mir-opt")
        self.assert_folded(self.mir_text("-O1", "--no-mir-opt"), folded=False,
                           label="-O1 --no-mir-opt")

    def test_unimplemented_optimisation_profiles_are_rejected(self):
        for flag in UNIMPLEMENTED_OPT_PROFILES:
            with self.subTest(flag=flag):
                result = self.run_driver(flag, "-fsyntax-only", "input.c")
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("error[cephyr.option]", result.stderr)
                self.assertIn(f"optimization profile '{flag}' is not implemented",
                              result.stderr)
                self.assertIn("use -O0, -O1, -O2, -O3, -Os, -Oz or -Overify",
                              result.stderr)
                self.assertEqual(result.stdout, "")

    def test_unrecognised_optimisation_levels_are_rejected(self):
        for flag in REJECTED_OPT_LEVELS:
            with self.subTest(flag=flag):
                self.assert_unrecognized(flag)

    # -- the only profiling facility ------------------------------------

    def test_moonstone_profile_to_a_file(self):
        """A file destination is accepted exactly when Prolific was built in."""
        report = self.work / "report.json"
        result = self.run_driver(f"--moonstone-profile={report}",
                                 "-fsyntax-only", "input.c")
        if self.prolific:
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stderr, "", result.stderr)
            self.assertTrue(report.exists(),
                            "an accepted profile request must write the report")
            document = json.loads(report.read_text(encoding="utf-8"))
            self.assertEqual(document.get("schema"), "moonstone.prolific/1")
            self.assertIn("complete", document)
            self.assertIsInstance(document.get("events"), list)
            self.assertTrue(document["events"], "an accepted report has no events")
            self.assertNotIn(NO_PROLIFIC_MESSAGE, result.stderr)
        else:
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn("error[cephyr.moonstone.profile]", result.stderr)
            self.assertIn(NO_PROLIFIC_MESSAGE, result.stderr)
            self.assertFalse(report.exists(),
                             "a rejected profile request must not write a file")

    def test_moonstone_profile_rejects_standard_output(self):
        """Standard output is never a valid profile destination."""
        result = self.run_driver("--moonstone-profile=-", "-fsyntax-only", "input.c")
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("error[cephyr.moonstone.profile]", result.stderr)
        self.assertIn(STDOUT_MESSAGE, result.stderr)
        if not self.prolific:
            # A build without Prolific reports the build limitation as well.
            self.assertIn(NO_PROLIFIC_MESSAGE, result.stderr)
        else:
            self.assertNotIn(NO_PROLIFIC_MESSAGE, result.stderr)

    def test_moonstone_profile_does_not_replace_code_output(self):
        """The profile is written *beside* the compiler output, never instead."""
        report = self.work / "report.json"
        result = self.run_driver("--moonstone-profile=report.json",
                                 "-S", "input.c", "-o", "out.s")
        assembly, profile = self.work / "out.s", report
        if self.prolific:
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(assembly.exists(), "the requested assembly was not written")
            self.assertTrue(assembly.stat().st_size > 0, "the assembly output is empty")
            self.assertTrue(profile.exists(), "the requested profile was not written")
            json.loads(profile.read_text(encoding="utf-8"))
        else:
            self.assertEqual(result.returncode, 1, result.stderr)
            self.assertIn(NO_PROLIFIC_MESSAGE, result.stderr)
            self.assertFalse(assembly.exists())
            self.assertFalse(profile.exists())

    # -- compilation profiles (not profiling) ---------------------------

    def write_config(self, text):
        path = self.work / "Cephyr.toml"
        path.write_text(textwrap.dedent(text).lstrip("\n"), encoding="utf-8")
        return path

    def test_unknown_profile_rejected_for_codegen(self):
        self.write_config("""
            target = "x86_64-linux-gnu"
            [profiles.qonly]
            passes = ["canonicalize"]
        """)
        result = self.run_driver("--profile=missing", "-S", "input.c", "-o", "out.s")
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("error[cephyr.qml.profile]", result.stderr)
        self.assertIn("unknown QML profile 'missing'", result.stderr)
        self.assertFalse((self.work / "out.s").exists())

    def test_unknown_compilation_profile_rejected_even_when_syntax_only(self):
        self.write_config("""
            target = "x86_64-linux-gnu"
            [profiles.comp]
            target = "x86_64-linux-gnu"
        """)
        result = self.run_driver("--profile=missing", "-fsyntax-only", "input.c")
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("error[cephyr.config.profile]", result.stderr)
        self.assertIn("unknown compilation profile 'missing'", result.stderr)

    def test_unknown_qml_profile_silently_ignored_when_frontend_only(self):
        """Pin the documented legacy silent acceptance (docs/PROFILING.md §2.1).

        This is current behaviour, not desired behaviour. If the Principal
        makes the driver reject the name here, this test must be updated with
        the new diagnostic.
        """
        self.write_config("""
            target = "x86_64-linux-gnu"
            [profiles.qonly]
            passes = ["canonicalize"]
        """)
        result = self.run_driver("--profile=missing", "-fsyntax-only", "input.c")
        self.assertEqual(result.returncode, 0,
                         f"expected silent acceptance, got: {result.stderr}")
        self.assertEqual(result.stderr, "",
                         f"expected no diagnostic for the silent case: {result.stderr}")
        self.assertEqual(result.stdout, "")

    def test_known_qml_profile_is_accepted(self):
        self.write_config("""
            target = "x86_64-linux-gnu"
            [profiles.qonly]
            passes = ["canonicalize"]
        """)
        result = self.run_driver("--profile=qonly", "-fsyntax-only", "input.c")
        self.assertEqual(result.returncode, 0, result.stderr)

    # -- help text is honest --------------------------------------------

    def test_help_advertises_no_pgo_or_cost_model_flag(self):
        result = self.run_driver("--help")
        self.assertEqual(result.returncode, 0, result.stderr)
        text = result.stdout.lower()
        # No PGO or cost-model *flag* is advertised. The words "cost model" may
        # appear only in the -Os/-Oz disclaimer, which is checked below.
        for needle in ("-fprofile", "--cost-model", "-fcost-model", "--emit-costs",
                       "--mca", "--coverage", "-ftest-coverage", "-fprofile-arcs",
                       "branch-probabilit", "-o learn", "-olearn", "-osuper",
                       "-ocustom"):
            self.assertNotIn(needle, text,
                             f"--help must not advertise {needle!r}:\n{result.stdout}")
        # The two profile-shaped options that do exist are advertised.
        self.assertIn("--profile name", text)
        self.assertIn("--moonstone-profile", text)
        # The accepted -O levels are documented, and the size disclaimer is
        # explicit rather than implied.
        for level in ("-o0", "-o1", "-o2, -o3", "-os, -oz", "-overify"):
            self.assertIn(level, text, f"--help should document {level.upper()}")
        self.assertIn("no size-specific cost model exists yet", text)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("cephyr", nargs="?", type=Path, default=default_driver(),
                        help="path to the cephyr driver (default: %(default)s)")
    global ARGS
    ARGS = parser.parse_args()
    if not ARGS.cephyr.exists():
        print(f"error: driver not found: {ARGS.cephyr}", file=sys.stderr)
        return 2
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(ProfileFlagTests)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
