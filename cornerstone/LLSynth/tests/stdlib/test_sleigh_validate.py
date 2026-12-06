"""Validate Ghidra SLEIGH sources through the generated std.Sleigh companion."""

import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


LLS = Path(__file__).resolve().parents[2]
DRIVER = LLS / "scripts" / "llsynth.pl"
BANK = LLS / "stdlib" / "Sleigh" / "bank"
LIBDIR = os.getenv("LLSYNTH_SLEIGH_LIBDIR") or os.getenv("LLSYNTH_NATIVE_LIBDIR")

SOURCE = r'''.language "SleighValidate"
.import std.Sleigh as SLEIGH
.skip /[\r\n]+/
.token LINE: String = /[^\r\n]+/
.rule Start
'syntax: query:LINE first:LINE second:LINE third:LINE fourth:LINE EOF
'semantics:
if $query == "validate" { return SLEIGH:validate($first, $second, "", ""); }
if $query == "validateFile" { return SLEIGH:validateFile($first, $second, $third); }
return "unknown";
.end
'''

STEM = (
    'define endian=little; define alignment=2; '
    'define space ram type=ram_space size=2 default; '
    'define space register type=register_space size=1; '
)


def diagnostics(report):
    return list(report.get("diagnostics") or [])


def pairs(report):
    return {(entry["severity"], entry["code"]) for entry in diagnostics(report)}


def codes(report):
    return {entry["code"] for entry in diagnostics(report)}


class SLEIGHValidateImports(unittest.TestCase):
    def test_module_without_native_library_at_generation(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            spec = work / "sleigh.llsynth"
            spec.write_text(SOURCE, encoding="utf-8")
            subprocess.run(
                ["perl", DRIVER, "--mode=interpret", "--manifest", "deps.json",
                 "-o", "tool.py", spec], cwd=work, check=True, capture_output=True,
                text=True, timeout=30,
            )
            dependencies = json.loads((work / "deps.json").read_text())["dependencies"]
            self.assertIn(str(LLS / "stdlib" / "Sleigh.llsynth"),
                          [entry["path"] for entry in dependencies])


@unittest.skipUnless(LIBDIR, "set LLSYNTH_SLEIGH_LIBDIR to the built SLEIGH companion")
class SLEIGHValidate(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.work = Path(temporary.name)
        cls.libdir = Path(LIBDIR).resolve()
        cls.env = os.environ.copy()
        for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"):
            existing = cls.env.get(key)
            cls.env[key] = str(cls.libdir) + (os.pathsep + existing if existing else "")
        cls.env["LLSYNTH_LIBRARY_PATH"] = str(cls.libdir)
        (cls.work / "main.llsynth").write_text(SOURCE, encoding="utf-8")
        subprocess.run(["perl", DRIVER, "--mode=interpret", "-T", "python3",
                        "-o", "tool.py", "main.llsynth"],
                       cwd=cls.work, check=True, timeout=30)
        cls.tools = [(sys.executable, "tool.py")]
        cc = shlex.split(os.getenv("CC", "cc"))
        if cc and shutil.which(cc[0]):
            subprocess.run(["perl", DRIVER, "--mode=interpret", "-T", "c11",
                            "-o", "tool.c", "main.llsynth"],
                           cwd=cls.work, check=True, timeout=30)
            subprocess.run([*cc, "-std=c11", "tool.c", "-L", cls.libdir,
                            "-lllsynth_sleigh", "-o", "tool"],
                           cwd=cls.work, check=True, timeout=30)
            cls.tools.append((str(cls.work / "tool"),))

    def query(self, *args, error=None):
        results = []
        for tool in self.tools:
            result = subprocess.run(
                tool, input="\n".join(map(str, args)) + "\n", cwd=self.work,
                env=self.env, capture_output=True, text=True, timeout=60,
            )
            if error is None:
                self.assertEqual(result.returncode, 0, (tool, result.stderr))
            else:
                self.assertNotEqual(result.returncode, 0, (tool, result.stdout))
                self.assertEqual(result.stdout, "")
                self.assertIn("SLEIGH:", result.stderr)
                self.assertIn(error, result.stderr)
            results.append(result.stdout.strip())
        self.assertTrue(all(reply == results[0] for reply in results))
        return results[0]

    def validate(self, source, filename="inline.slaspec", error=None):
        return json.loads(self.query("validate", source, filename, "-", "-",
                                     error=error))

    def validate_file(self, path, include_paths="-", defines="-", error=None):
        return json.loads(self.query("validateFile", path, include_paths, defines,
                                     "-", error=error))

    def assert_report_shape(self, report, filename=None):
        self.assertEqual(report["format"], "llsynth-sleigh-validation")
        self.assertEqual(report["version"], 1)
        if filename is not None:
            self.assertEqual(report["file"], str(filename))
        self.assertIsInstance(report["valid"], bool)
        self.assertEqual(set(report["counts"]), {"error", "warning", "info"})
        self.assertIsInstance(report["diagnostics"], list)
        for entry in diagnostics(report):
            self.assertEqual(set(entry),
                             {"severity", "code", "message", "location"})
            self.assertIn(entry["severity"], {"error", "warning", "info"})
            self.assertTrue(entry["code"].startswith("SLEIGH"))
            self.assertIsInstance(entry["message"], str)
            location = entry["location"]
            self.assertEqual(set(location), {"file", "line", "column"})
            self.assertIsInstance(location["line"], int)
            self.assertIsInstance(location["column"], int)
        counts = {"error": 0, "warning": 0, "info": 0}
        for entry in diagnostics(report):
            counts[entry["severity"]] += 1
        self.assertEqual(counts, report["counts"])
        self.assertEqual(report["valid"], counts["error"] == 0)

    #
    # Real bank architectures
    #
    def test_toy_bank_validates(self):
        path = BANK / "Toy" / "data" / "languages" / "toy_be.slaspec"
        report = self.validate_file(path)
        self.assert_report_shape(report, path)
        self.assertTrue(report["valid"])
        self.assertEqual(report["counts"]["error"], 0)

    def test_riscv_bank_validates(self):
        path = BANK / "RISCV" / "data" / "languages" / "riscv.lp64d.slaspec"
        report = self.validate_file(path)
        self.assert_report_shape(report, path)
        self.assertTrue(report["valid"])
        self.assertEqual(report["counts"]["error"], 0)

    def test_6502_bank_validates(self):
        path = BANK / "6502" / "data" / "languages" / "6502.slaspec"
        report = self.validate_file(path)
        self.assert_report_shape(report, path)
        self.assertTrue(report["valid"])
        self.assertEqual(report["counts"]["error"], 0)

    def test_jvm_bank_validates(self):
        path = BANK / "JVM" / "data" / "languages" / "JVM.slaspec"
        report = self.validate_file(path)
        self.assert_report_shape(report, path)
        self.assertTrue(report["valid"])
        self.assertEqual(report["counts"]["error"], 0)

    #
    # Deliberate errors
    #
    def test_duplicate_names(self):
        source = STEM + (
            'define space ram type=ram_space size=2; '
            'define token t (8) a=(0,7); define token t (8) b=(0,7); '
            'define context c x=(0,3); define context c x=(4,7); '
            'define pcodeop p; define pcodeop p; '
            'define register offset=0 size=2 [ r0 r0 ];'
        )
        report = self.validate(source)
        self.assert_report_shape(report, "inline.slaspec")
        self.assertFalse(report["valid"])
        self.assertIn(("error", "SLEIGH001"), pairs(report))

    def test_token_and_context_field_bounds(self):
        source = STEM + (
            'define token t (8) a=(0,7) b=(0,9) c=(5,3); '
            'define context c x=(3,1);'
        )
        report = self.validate(source)
        self.assertFalse(report["valid"])
        self.assertGreaterEqual(report["counts"]["error"], 3)
        self.assertEqual(codes(report), {"SLEIGH010"})

    def test_token_width_alignment_warning(self):
        source = STEM + 'define token odd (12) o=(0,11);'
        report = self.validate(source)
        self.assertTrue(report["valid"])
        self.assertIn(("warning", "SLEIGH011"), pairs(report))

    def test_attachment_widths_and_values(self):
        source = STEM + (
            'define token t (8) f=(0,1); '
            'attach values [ f ] [ 0 1 2 ]; '
            'attach values [ f ] [ 0 1 nope _ ];'
        )
        report = self.validate(source)
        self.assertFalse(report["valid"])
        self.assertIn(("error", "SLEIGH020"), pairs(report))
        self.assertIn(("warning", "SLEIGH021"), pairs(report))

    def test_pcode_control_flow(self):
        source = STEM + (
            'define token t (8) f=(0,1); '
            ':foo is f=0 { <a> goto <b>; <a> local t:2; local t:2; }'
        )
        report = self.validate(source)
        self.assertFalse(report["valid"])
        self.assertIn(("error", "SLEIGH030"), pairs(report))
        self.assertIn(("error", "SLEIGH031"), pairs(report))

    def test_table_references(self):
        source = STEM + (
            'define token t (8) f=(0,1); '
            ':foo is f=0 { build nope; crossbuild other; } '
            'with empty: f=1 { }'
        )
        report = self.validate(source)
        self.assertFalse(report["valid"])
        self.assertIn(("error", "SLEIGH040"), pairs(report))
        self.assertIn(("error", "SLEIGH041"), pairs(report))

    def test_contradictory_endianness(self):
        source = (
            'define endian=little; define alignment=1; '
            'define space ram type=ram_space size=2 default endian=big; '
            'define token t (8) f=(0,1);'
        )
        report = self.validate(source)
        self.assertFalse(report["valid"])
        self.assertEqual(codes(report), {"SLEIGH070"})

    def test_token_endian_override_is_allowed(self):
        source = (
            'define endian=little; define alignment=1; '
            'define space ram type=ram_space size=2 default; '
            'define token t (8) endian=big f=(0,7);'
        )
        report = self.validate(source)
        self.assertTrue(report["valid"])
        self.assertNotIn("SLEIGH070", codes(report))

    def test_register_range_conflict_and_alias(self):
        source = STEM + (
            'define register offset=0 size=2 [ r0 ]; '
            'define register offset=4 size=2 [ r0 ]; '
            'define register offset=8 size=2 [ alias ]; '
            'define register offset=8 size=2 [ alias ];'
        )
        report = self.validate(source)
        self.assertFalse(report["valid"])
        self.assertIn(("error", "SLEIGH072"), pairs(report))
        self.assertIn(("warning", "SLEIGH002"), pairs(report))

    def test_duplicate_constructor_display_shape(self):
        source = STEM + (
            'define token t (8) f=(0,1); '
            ':dup is f=0 { } :dup is f=1 { }'
        )
        report = self.validate(source)
        self.assertTrue(report["valid"])
        self.assertIn(("warning", "SLEIGH052"), pairs(report))

    def test_duplicate_constructor_display_shape_is_aggregated(self):
        source = STEM + (
            'define token t (8) f=(0,3); '
            ':dup is f=0 { } :dup is f=1 { } :dup is f=2 { }'
        )
        report = self.validate(source)
        self.assertTrue(report["valid"])
        matches = [entry for entry in diagnostics(report)
                   if entry["code"] == "SLEIGH052"]
        self.assertEqual(len(matches), 1)
        self.assertIn("3 constructors share assembly shape 'dup'",
                      matches[0]["message"])
        self.assertIn("(first: ", matches[0]["message"])
        self.assertEqual(matches[0]["severity"], "warning")

    #
    # Valid input with warnings and informational notes
    #
    def test_warnings_report_shape_and_missing_directives(self):
        source = (
            'define space ram type=ram_space size=2; '
            'define token t (8) f=(0,1); '
            'Tbl: ":x" is f=0 { } '
            ':foo is bogus & f=0 unimpl; '
            ':bar is Tbl=1 { }'
        )
        report = self.validate(source)
        self.assert_report_shape(report, "inline.slaspec")
        self.assertTrue(report["valid"])
        self.assertEqual(report["counts"]["error"], 0)
        self.assertGreater(report["counts"]["warning"], 0)
        self.assertEqual(report["counts"]["info"], 1)
        self.assertIn(("warning", "SLEIGH060"), pairs(report))
        self.assertIn(("warning", "SLEIGH061"), pairs(report))
        self.assertIn(("warning", "SLEIGH062"), pairs(report))
        self.assertIn(("warning", "SLEIGH050"), pairs(report))
        self.assertIn(("warning", "SLEIGH051"), pairs(report))
        self.assertIn(("info", "SLEIGH090"), pairs(report))

    def test_report_is_deterministic(self):
        source = STEM + 'define token t (8) f=(0,1); :foo is bogus & f=0 { }'
        first = self.query("validate", source, "inline.slaspec", "-", "-")
        second = self.query("validate", source, "inline.slaspec", "-", "-")
        self.assertEqual(first, second)

    def test_parse_failures_raise(self):
        self.query("validate", 'define space ram type="oops;', "bad.slaspec",
                   "-", "-", error="unterminated string literal")
        self.query("validateFile", "absent.slaspec", "-", "-", "-",
                   error="cannot open")


if __name__ == "__main__":
    unittest.main()
