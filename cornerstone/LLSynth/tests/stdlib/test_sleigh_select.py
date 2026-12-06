"""Select SLEIGH instruction sequences through the std.SleighSelect companion.

The tests drive a generated tool (Python and, when a C compiler is available,
C11) that imports std.SleighSelect.  They cover the BURS cost choice, macro
rewriting and its limits, rules derived from constructor p-code, diagnostics,
and deterministic tie-breaking.
"""

import ctypes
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
LIBRARY = "libllsynth_sleigh_select.so"
LIBDIR = (os.getenv("LLSYNTH_SLEIGHSELECT_LIBDIR")
          or os.getenv("LLSYNTH_NATIVE_LIBDIR"))
HAVE_LIBRARY = bool(LIBDIR) and (Path(LIBDIR) / LIBRARY).is_file()

SOURCE = r'''.language "SleighSelectProbe"
.import std.SleighSelect as SELECT
.skip /[\r\n]+/
.token LINE: String = /[^\r\n]+/
.rule Start
'syntax: query:LINE first:LINE second:LINE third:LINE fourth:LINE EOF
'semantics:
if $query == "version" { return SELECT:version(); }
if $query == "select" {
    let specSource = $first;
    let name = $second;
    let ruleText = $fourth;
    if specSource == "-" { specSource = ""; }
    if name == "-" { name = ""; }
    if ruleText == "-" { ruleText = ""; }
    return SELECT:select(specSource, name, "", "", $third, ruleText);
}
if $query == "selectFile" {
    let ruleText = $third;
    if ruleText == "-" { ruleText = ""; }
    return SELECT:selectFile($first, "", "", $second, ruleText);
}
if $query == "deriveRules" { return SELECT:deriveRules($first, "", ""); }
return "unknown";
.end
'''

RULES_BASIC = (
    '(rules '
    '(rule add-rr cost=1 match=(add $a $b) emit=(ADD $a $b) '
    'assembly="add {a}, {b}") '
    '(rule add-imm cost=1 match=(add $x (const $k)) emit=(ADDI $x $k) '
    'assembly="addi {x}, {k}" where=(signed $k 12)) '
    '(rule shl-imm cost=1 match=(shl $x (const $k)) emit=(SHLI $x $k) '
    'assembly="shli {x}, {k}" where=(unsigned $k 6)) '
    '(rule li cost=2 match=(const $k) emit=(LI $k) assembly="li {k}"))'
)

# A small RISC-like SLEIGH model: registers are attached to the rd/rs1/rs2
# fields, `imm` is a plain token field and therefore an immediate operand.
SPEC = "\n".join([
    "define endian=little;",
    "define alignment=4;",
    "define space ram type=ram_space size=4 default;",
    "define register offset=0 size=4 [ r0 r1 r2 r3 ];",
    "define token instr (32) opcode=(0,6) rd=(7,11) rs1=(15,19) "
    "rs2=(20,24) imm=(25,31);",
    "attach variables [ rd rs1 rs2 ] [ "
    "r0 r1 r2 r3 r0 r1 r2 r3 r0 r1 r2 r3 r0 r1 r2 r3 ];",
    ":add rd, rs1, rs2 is opcode=0x33 & rd & rs1 & rs2 { rd = rs1 + rs2; }",
    ":addi rd, rs1, imm is opcode=0x13 & rd & rs1 & imm { rd = rs1 + imm; }",
    ":lw rd, rs1, imm is opcode=0x03 & rd & rs1 & imm "
    "{ rd = *[ram]:4 (rs1 + imm); }",
    ":copy rd, rs1 is opcode=0x13 & rd & rs1 { rd = rs1; }",
    "",
])


def constructor_names(document):
    return [entry["constructor"] for entry in document["instructions"]]


class SleighSelectImports(unittest.TestCase):
    def test_module_without_native_library_at_generation(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            spec = work / "select.llsynth"
            spec.write_text(SOURCE, encoding="utf-8")
            subprocess.run(
                ["perl", DRIVER, "--mode=interpret", "--manifest", "deps.json",
                 "-o", "tool.py", spec], cwd=work, check=True,
                capture_output=True, text=True, timeout=30,
            )
            dependencies = json.loads(
                (work / "deps.json").read_text())["dependencies"]
            self.assertIn(str(LLS / "stdlib" / "SleighSelect.llsynth"),
                          [entry["path"] for entry in dependencies])


@unittest.skipUnless(HAVE_LIBRARY,
                     "set LLSYNTH_SLEIGHSELECT_LIBDIR to the built companion")
class SleighSelectNative(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.work = Path(temporary.name)
        cls.libdir = Path(LIBDIR).resolve()
        cls.env = os.environ.copy()
        for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"):
            existing = cls.env.get(key)
            cls.env[key] = str(cls.libdir) + (
                os.pathsep + existing if existing else "")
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
            subprocess.run([*cc, "-std=c11", "tool.c", "-L", str(cls.libdir),
                            "-lllsynth_sleigh_select", "-o", "tool"],
                           cwd=cls.work, check=True, timeout=60)
            cls.tools.append((str(cls.work / "tool"),))
        cls.spec_path = cls.work / "selection.slaspec"
        cls.spec_path.write_text(SPEC, encoding="utf-8")

    def query(self, *args, error=None):
        results = []
        # Empty arguments are sent as "-" because the LINE token needs at
        # least one character per line; the probe maps "-" back to "".
        payload = "\n".join(
            "-" if str(argument) == "" else str(argument)
            for argument in args) + "\n"
        for tool in self.tools:
            result = subprocess.run(
                tool, input=payload, cwd=self.work, env=self.env,
                capture_output=True, text=True, timeout=60,
            )
            if error is None:
                self.assertEqual(result.returncode, 0, (tool, result.stderr))
            else:
                self.assertNotEqual(result.returncode, 0,
                                    (tool, result.stdout))
                self.assertEqual(result.stdout.strip(), "")
                self.assertIn("SLEIGH selection:", result.stderr)
                for fragment in ([error] if isinstance(error, str) else error):
                    self.assertIn(fragment, result.stderr)
            results.append(result.stdout.strip())
        self.assertTrue(all(reply == results[0] for reply in results),
                        results)
        return results[0]

    def select(self, tree, rules, spec="", filename="inline.slaspec"):
        return json.loads(self.query("select", spec, filename, tree, rules))

    def select_file(self, tree, rules=""):
        return json.loads(self.query("selectFile", self.spec_path, tree,
                                     rules, "-"))

    #
    # BURS cost choice
    #
    def test_burs_prefers_immediate_and_shift_tiles(self):
        document = self.select("(add (shl a (const 2)) (const 3))",
                               RULES_BASIC)
        self.assertEqual(document["format"], "llsynth-sleigh-selection")
        self.assertEqual(document["version"], 1)
        self.assertEqual(document["cost"], 2)
        self.assertEqual(constructor_names(document), ["SHLI", "ADDI"])
        self.assertEqual(document["emitted"],
                         "shli a, 2\naddi (shl a (const 2)), 3")
        self.assertEqual([entry["cost"] for entry in document["instructions"]],
                         [1, 1])
        self.assertEqual(document["instructions"][1]["pattern"],
                         "(add $x (const $k))")

    def test_burs_falls_back_to_register_form(self):
        document = self.select("(add a b)", RULES_BASIC)
        self.assertEqual(document["cost"], 1)
        self.assertEqual(constructor_names(document), ["ADD"])
        self.assertEqual(document["emitted"], "add a, b")

    def test_where_predicate_forces_constant_materialization(self):
        document = self.select("(add a (const 9999))", RULES_BASIC)
        # add-imm is rejected by `(signed $k 12)`, so the constant needs `li`.
        self.assertEqual(document["cost"], 3)
        self.assertEqual(constructor_names(document), ["LI", "ADD"])
        self.assertEqual(document["emitted"],
                         "li 9999\nadd a, (const 9999)")

    def test_assign_destination_is_bound_for_placeholders(self):
        document = self.select("(assign r0 (add r1 (const 3)))", RULES_BASIC)
        self.assertEqual(document["destination"], "r0")
        self.assertEqual(document["emitted"], "addi r1, 3")
        self.assertEqual(document["expanded"],
                         "(add r1 (const 3))")

    #
    # Macros
    #
    def test_macro_rewrites_tree_and_patterns(self):
        rules = (
            '(macros (macro inc (inc $x) (add $x (const 1)))) '
            '(rules (rule inc-rule cost=1 match=(inc $x) '
            'emit=(INCI $x) assembly="inci {x}"))'
        )
        from_tree = self.select("(inc a)", rules)
        self.assertEqual(from_tree["emitted"], "inci a")
        self.assertEqual(from_tree["macros"]["rewrites"], 1)
        # The rule pattern is expanded too: an ordinary `add` tree matches.
        from_pattern = self.select("(add a (const 1))", rules)
        self.assertEqual(from_pattern["emitted"], "inci a")
        self.assertEqual(from_pattern["macros"]["rewrites"], 0)

    def test_macro_cycle_is_reported_and_bounded(self):
        rules = (
            '(macros (macro ab (f $x) (g $x)) (macro ba (g $x) (f $x))) '
            '(rules (rule f-rule cost=1 match=(f $x) emit=(F $x) '
            'assembly="f {x}"))'
        )
        document = self.select("(f a)", rules)
        self.assertEqual(document["emitted"], "f a")
        self.assertTrue(any("cycle" in note
                            for note in document["macros"]["notes"]),
                        document["macros"])

    def test_macro_limit_is_an_error(self):
        rules = (
            '(macros (macro grow (f $x) (f (f $x)))) '
            '(options macro-limit=4) '
            '(rules (rule nop-rule cost=0 match=(leaf $x) emit=(NOP) '
            'assembly="nop"))'
        )
        self.query("select", "", "inline.slaspec", "(f a)", rules,
                   error="limit")

    def test_sequence_emit_and_consuming_rule(self):
        rules = (
            '(rules '
            '(rule pair cost=2 match=(mul $a $b) '
            'emit=(seq (MULH $a $b) (MULL $a $b))) '
            '(rule reg cost=0 match=(reg $r) emit=none assembly=""))'
        )
        document = self.select("(mul (reg x) (reg y))", rules)
        self.assertEqual(document["cost"], 2)
        self.assertEqual(constructor_names(document), ["MULH", "MULL"])
        self.assertEqual(document["emitted"], "MULH (reg x), (reg y)\n"
                                             "MULL (reg x), (reg y)")
        self.assertEqual(document["instructions"][0]["pattern"],
                         "(mul $a $b)")

    def test_derive_rules_on_bundled_architecture(self):
        path = BANK / "6502" / "data" / "languages" / "6502.slaspec"
        if not path.is_file():
            self.skipTest("bundled 6502 SLEIGH model is absent")
        document = json.loads(self.query("deriveRules", path, "-", "-", "-"))
        self.assertGreater(document["constructors"], 40)
        self.assertIsInstance(document["rules"], list)
        self.assertTrue(document["rules"])
        for rule in document["rules"]:
            self.assertTrue(rule["derived"])
            self.assertGreaterEqual(rule["cost"], 1)
            self.assertTrue(rule["assembly"])
        reasons = {entry["reason"] for entry in document["skipped"]}
        self.assertTrue(any("memory" in reason for reason in reasons), reasons)

    #
    # Derived rules
    #
    def test_derive_rules_from_pcode(self):
        document = json.loads(self.query("deriveRules", self.spec_path,
                                         "-", "-", "-"))
        self.assertEqual(document["format"], "llsynth-sleigh-selection")
        self.assertEqual(document["constructors"], 4)
        by_name = {entry["name"]: entry for entry in document["rules"]}
        self.assertIn("add", by_name)
        self.assertIn("addi", by_name)
        self.assertEqual(by_name["add"]["pattern"], "(+ $rs1 $rs2)")
        self.assertEqual(by_name["add"]["destination"], "rd")
        self.assertEqual(by_name["add"]["assembly"], "add {rd}, {rs1}, {rs2}")
        self.assertEqual(by_name["addi"]["pattern"],
                         "(+ $rs1 (const $imm))")
        self.assertEqual(by_name["addi"]["assembly"],
                         "addi {rd}, {rs1}, {imm}")
        self.assertEqual(by_name["addi"]["cost"], 4)
        self.assertEqual(by_name["addi"]["encodingBits"], 32)

        skipped = {entry["mnemonic"]: entry["reason"]
                   for entry in document["skipped"]}
        self.assertIn("lw", skipped)
        self.assertIn("memory", skipped["lw"])
        self.assertIn("copy", skipped)
        self.assertIn("copy", skipped["copy"])

    def test_select_with_derived_rules(self):
        document = self.select_file("(assign r0 (add r1 (const 3)))")
        self.assertEqual(constructor_names(document), ["addi"])
        self.assertEqual(document["emitted"], "addi r0, r1, 3")
        self.assertEqual(document["cost"], 4)

        register = self.select_file("(add r1 r2)")
        self.assertEqual(constructor_names(register), ["add"])
        self.assertEqual(register["emitted"], "add rd, r1, r2")

        # The source API derives from an inline specification as well.
        inline = " ".join(SPEC.split())
        derived = self.select("(assign r0 (add r1 (const 3)))", "",
                              spec=inline, filename="inline.slaspec")
        self.assertEqual(derived["emitted"], "addi r0, r1, 3")

    #
    # Diagnostics
    #
    def test_unreachable_node_reports_candidates(self):
        rules = ('(rules (rule add-imm cost=1 match=(add $x (const $k)) '
                 'emit=(ADDI $x $k) assembly="addi {x}, {k}"))')
        self.query("select", "", "inline.slaspec",
                   "(add (const 5) (const 9))", rules,
                   error=["no selection", "(const 5)", "candidates"])

    def test_malformed_tree_is_rejected(self):
        self.query("select", "", "inline.slaspec", "(add x", RULES_BASIC,
                   error=["tree:", "unterminated"])
        self.query("select", "", "inline.slaspec", "(add x y) (mul a b)",
                   RULES_BASIC, error="exactly one")

    def test_unknown_predicate_is_rejected(self):
        rules = ('(rules (rule q cost=1 match=(add $x (const $k)) '
                 'emit=(Q $x $k) assembly="q {x}" where=(bogus $k)))')
        self.query("select", "", "inline.slaspec", "(add x (const 1))", rules,
                   error="unknown where predicate")

    def test_unbound_placeholder_is_rejected(self):
        rules = ('(rules (rule r cost=1 match=(add $a $b) emit=(ADD $a $b) '
                 'assembly="add {missing}"))')
        self.query("select", "", "inline.slaspec", "(add x y)", rules,
                   error="{missing}")

    #
    # Determinism
    #
    def test_ties_break_by_name_then_source_order(self):
        rules = (
            '(rules '
            '(rule zeta cost=1 match=(add $a $b) emit=(Z $a $b) '
            'assembly="z {a}, {b}") '
            '(rule alpha cost=1 match=(add $a $b) emit=(A $a $b) '
            'assembly="a {a}, {b}"))'
        )
        first = self.select("(add x y)", rules)
        second = self.select("(add x y)", rules)
        self.assertEqual(first["emitted"], "a x, y")
        self.assertEqual(first["emitted"], second["emitted"])
        self.assertEqual(constructor_names(first), ["A"])

        same_name = (
            '(rules '
            '(rule t cost=1 match=(add $a $b) emit=(FIRST $a $b) '
            'assembly="first {a}, {b}") '
            '(rule t cost=1 match=(add $a $b) emit=(SECOND $a $b) '
            'assembly="second {a}, {b}"))'
        )
        document = self.select("(add x y)", same_name)
        self.assertEqual(document["emitted"], "first x, y")

    def test_version(self):
        self.assertEqual(self.query("version", "-", "-", "-", "-"), "1.0.0")


@unittest.skipUnless(HAVE_LIBRARY,
                     "set LLSYNTH_SLEIGHSELECT_LIBDIR to the built companion")
class SleighSelectCtypes(unittest.TestCase):
    """Call the C ABI directly so the generated tool cannot mask a defect."""

    @classmethod
    def setUpClass(cls):
        cls.lib = ctypes.CDLL(str(Path(LIBDIR) / LIBRARY))
        cls.lib.llsynth_sleigh_select.restype = ctypes.c_char_p
        cls.lib.llsynth_sleigh_select.argtypes = [ctypes.c_char_p] * 6
        cls.lib.llsynth_sleigh_error.restype = ctypes.c_char_p

    def call(self, tree, rules):
        return self.lib.llsynth_sleigh_select(
            b"", b"", b"", b"", tree.encode(), rules.encode())

    def test_selects_and_reports_errors(self):
        result = self.call("(add (shl a (const 2)) (const 3))",
                           RULES_BASIC)
        self.assertTrue(result)
        document = json.loads(result)
        self.assertEqual(document["cost"], 2)
        self.assertEqual(constructor_names(document), ["SHLI", "ADDI"])

        self.assertEqual(self.call("(add x", RULES_BASIC), b"")
        message = self.lib.llsynth_sleigh_error().decode()
        self.assertIn("tree:", message)

    def test_thread_local_error_clears_on_success(self):
        self.call("(add x", RULES_BASIC)
        self.assertTrue(self.lib.llsynth_sleigh_error())
        self.assertTrue(self.call("(add a b)", RULES_BASIC))
        self.assertEqual(self.lib.llsynth_sleigh_error(), b"")


if __name__ == "__main__":
    unittest.main()
