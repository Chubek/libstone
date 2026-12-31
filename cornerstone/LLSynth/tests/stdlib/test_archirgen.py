"""Integration with the real ArchBE generator and Henpeck CCLog plugin."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[4]
DRIVER = ROOT / "cornerstone/LLSynth/scripts/llsynth.pl"
BRIDGE = ROOT / "archstone/ArchML/tools/archml-llsynth"
PROFILE = ROOT / "archstone/ArchML/stdspec/riscv/rv64im.arch"


class ArchIRGenTest(unittest.TestCase):
    def run_cmd(self, *args, data=None, ok=True):
        result = subprocess.run([str(x) for x in args], input=data, text=True,
                                capture_output=True, timeout=120)
        self.assertEqual(result.returncode == 0, ok, result.stderr + result.stdout[:500])
        return result.stdout

    def test_artifacts(self):
        bundle = json.loads(self.run_cmd(sys.executable, BRIDGE, "generate", "typed-tac", PROFILE))
        self.assertEqual(bundle["architectures"], ["RISCV64IM"])
        self.assertIn(str(PROFILE), bundle["dependencies"])
        self.assertGreater(len([p for p in bundle["dependencies"] if p.endswith(".arch")]), 1)
        with tempfile.TemporaryDirectory() as tmp:
            spec = Path(tmp) / "spec.llsynth"
            output = Path(tmp) / "tool.py"
            spec.write_text(f'''.import std.ArchIRGen as IR
.archirgen typed-tac from "{PROFILE}"
.artifact header "IR.h"
.end
.rule Start
'syntax: EOF
'semantics: return header();
.end
''')
            self.run_cmd("perl", DRIVER, "--mode=interpret", "-T", "python3", "-o", output, spec)
            self.assertEqual(self.run_cmd(sys.executable, output, "--interpret", data=""),
                             bundle["files"]["IR.h"] + "\n")
            spec.write_text(spec.read_text().replace('"IR.h"', '"not-an-artifact"'))
            self.run_cmd("perl", DRIVER, "--mode=interpret", "-T", "python3", "-o", output, spec, ok=False)

    def test_cclog(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            self.run_cmd("c++", "-std=c++17", "-O0", "-I"+str(ROOT/"firestone"),
                         "-I"+str(ROOT/"headstone/SMTLIB2/include"),
                         ROOT/"cornerstone/Henpeck/Plugins/tests/generators.cpp", "-o", work/"gen")
            self.run_cmd(work/"gen", work/"fixtures")
            cc = work/"fixtures/cc"
            front = work/"frontend.py"
            self.run_cmd("perl", DRIVER, "--mode=interpret", "-T", "python3", "-o", front, cc/"frontend.llsynth")
            for expression, expected in [
                ("Eq(Add(Lit(12),Lit(34)),Lit(46))", "1"),
                ("And(Not(False()),NaturalEq(S(N(12)),N(13)))", "1"),
                ("BoolValue(false)", "0"),
                ("LiteralEq()", "1"),
            ]:
                with self.subTest(expression=expression):
                    tokens = self.run_cmd(sys.executable, front, "--interpret", data=expression)
                    out = work/"out"
                    self.run_cmd(sys.executable, BRIDGE, "lower-cclog", "--model", cc/"lowering.json",
                                 "-o", out, "--force", data=tokens)
                    meta = json.loads((out/"CCLogLowering.json").read_text())
                    self.assertEqual((meta["type"], meta["value"]), ("Bool", expected))
                    self.run_cmd("cc", "-std=c99", out/"IR.c", out/"BuildProgram.c", "-o", work/"emit")
                    self.assertIn("IR_PROGRAM_END()", self.run_cmd(work/"emit"))
            for expression in ["Eq(True(),Lit(1))", "NaturalEq(N(-1),N(1))", "True() trailing"]:
                self.run_cmd(sys.executable, front, "--interpret", data=expression, ok=False)
            tokens = self.run_cmd(sys.executable, front, "--interpret", data="Eq(Add(Lit(9223372036854775807),Lit(1)),Lit(0))")
            self.run_cmd(sys.executable, BRIDGE, "lower-cclog", "--model", cc/"lowering.json",
                         "-o", work/"bad", data=tokens, ok=False)
            self.run_cmd(sys.executable, BRIDGE, "lower-cclog", "--model", cc/"lowering.json",
                         "-o", work/"bad", data='["True","(",")","junk"]', ok=False)


if __name__ == "__main__":
    unittest.main()
