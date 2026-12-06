"""Parse Ghidra SLEIGH sources through the generated std.Sleigh companion."""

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

SOURCE = r'''.language "SleighInspect"
.import std.Sleigh as SLEIGH
.skip /[\r\n]+/
.token LINE: String = /[^\r\n]+/
.rule Start
'syntax: query:LINE first:LINE second:LINE third:LINE EOF
'semantics:
if $query == "version" { return SLEIGH:version(); }
if $query == "parseFile" {
    let includePaths = $second;
    let defines = $third;
    if includePaths == "-" { includePaths = ""; }
    if defines == "-" { defines = ""; }
    return SLEIGH:parseFile($first, includePaths, defines);
}
if $query == "preprocessFile" {
    let includePaths = $second;
    let defines = $third;
    if includePaths == "-" { includePaths = ""; }
    if defines == "-" { defines = ""; }
    return SLEIGH:preprocessFile($first, includePaths, defines);
}
if $query == "parse" { return SLEIGH:parse($first, $second, "", ""); }
if $query == "lex" { return SLEIGH:lex($first, $second); }
return "unknown";
.end
'''

# A single line of SLEIGH keeps the line-oriented test protocol simple.  It
# exercises tokens/fields, a context, all three attachment kinds, a p-codeop,
# a macro, and a constructor with pattern, disassembly actions, and p-code.
INLINE = (
    'define endian=little; define alignment=2; '
    'define space ram type=ram_space size=2 default; '
    'define space register type=register_space size=1; '
    'define register offset=0x10 size=2 [ r0 r1 ]; '
    'define token op (8) op=(0,7) reg=(0,3) mode=(4,5) signed; '
    'define context ctx switch_mode=(0,1) noflow; '
    'attach names [ op ] [ "one" "two" ]; '
    'attach values [ reg ] [ 0 1 ]; '
    'attach variables [ reg ] [ r0 r1 r0 r1 r0 r1 r0 r1 r0 r1 r0 r1 r0 r1 r0 r1 ]; '
    'define pcodeop myop; '
    'macro addflags(a, b) { local t:2; t = a + b; myop(t, a); '
    'if (t == 0) goto <done>; <done> return; } '
    ':add rd, rs is op=0x1 & reg & rd & rs '
    '{ local tmp:2; tmp = rd + rs; myop(tmp, 1); '
    'if (tmp == 0) goto <skip>; rd = tmp; <skip> export *[const]:2 tmp; }'
)


def walk(value):
    """Yield every dict in a nested JSON value."""
    if isinstance(value, dict):
        yield value
        for child in value.values():
            yield from walk(child)
    elif isinstance(value, list):
        for child in value:
            yield from walk(child)


def kinds(value):
    return {node["kind"] for node in walk(value)
            if isinstance(node.get("kind"), str)}


def find_named_call(value, name):
    return any(node.get("kind") == "call" and node.get("name") == name
               for node in walk(value))


def all_constructors(document):
    constructors = list(document.get("constructors") or [])
    for block in document.get("withBlocks") or []:
        constructors.extend(block.get("constructors") or [])
    return constructors


def constructor_named(document, name):
    for constructor in all_constructors(document):
        display = (constructor.get("display") or "").replace(":", " ")
        spellings = display.replace(",", " ").split()
        mnemonic = (constructor.get("mnemonic") or "").replace(":", "")
        if name == mnemonic or name in spellings:
            return constructor
    return None


def token_named(document, name):
    for token in document.get("tokens") or []:
        if token.get("name") == name:
            return token
    return None


def field_map(token):
    return {field["name"]: field for field in token.get("fields") or []}


class SLEIGHImports(unittest.TestCase):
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
class SLEIGHNative(unittest.TestCase):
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

    def parse_file(self, path, include_paths="-", defines="-"):
        return json.loads(self.query("parseFile", path, include_paths, defines))

    #
    # Real bank architectures
    #
    def test_toy_big_endian_tokens_patterns_and_macros(self):
        document = self.parse_file(BANK / "Toy" / "data" / "languages" / "toy_be.slaspec")
        self.assertEqual((document["format"], document["version"]), ("llsynth-sleigh", 1))
        self.assertEqual(document["endian"], "big")
        self.assertEqual(document["alignment"], 1)
        self.assertIn("toy.sinc", document["includes"])

        token = token_named(document, "instr")
        self.assertIsNotNone(token)
        self.assertEqual(token["size"], 16)
        fields = field_map(token)
        self.assertEqual((fields["simm0010"]["low"], fields["simm0010"]["high"]), (0, 10))
        self.assertIn("signed", fields["simm0010"]["attributes"])
        self.assertEqual(token["endian"], "unspecified")
        self.assertFalse(token["hasExplicitEndian"])

        self.assertGreater(len(document["constructors"]), 50)
        add = constructor_named(document, "add")
        self.assertIsNotNone(add)
        pattern_kinds = kinds(add["pattern"])
        self.assertIn("constraint", pattern_kinds)
        self.assertTrue(pattern_kinds & {"and", "or"})
        semantics = add["semantics"]
        self.assertIn("assign", kinds(semantics))
        self.assertTrue(find_named_call(semantics, "addflags"))
        expression_kinds = kinds(semantics)
        self.assertIn("binary", expression_kinds)

        self.assertIn("variables",
                      {attachment["kind"] for attachment in document["attachments"]})
        self.assertIn("resultflags", {macro["name"] for macro in document["macros"]})

    def test_6502_little_endian_ellipsis_and_macros(self):
        document = self.parse_file(BANK / "6502" / "data" / "languages" / "6502.slaspec")
        self.assertEqual(document["endian"], "little")
        self.assertEqual(document["alignment"], 1)

        token = token_named(document, "opbyte")
        self.assertIsNotNone(token)
        self.assertEqual(token["size"], 8)
        fields = field_map(token)
        self.assertEqual((fields["op"]["low"], fields["op"]["high"]), (0, 7))
        data8 = field_map(token_named(document, "data8"))
        self.assertIn("signed", data8["rel"]["attributes"])

        adc = constructor_named(document, "ADC")
        self.assertIsNotNone(adc)
        self.assertIn("ellipsis", kinds(adc["pattern"]))
        self.assertGreater(len(document["constructors"]), 40)
        self.assertIn("popSR", {macro["name"] for macro in document["macros"]})

    def test_riscv_64_bit_architecture(self):
        document = self.parse_file(
            BANK / "RISCV" / "data" / "languages" / "riscv.lp64d.slaspec")
        self.assertEqual(document["endian"], "little")
        self.assertIn("riscv.reg.sinc", document["includes"])

        token = token_named(document, "instr")
        self.assertIsNotNone(token)
        self.assertEqual(token["size"], 32)
        fields = field_map(token)
        self.assertEqual((fields["op0001"]["low"], fields["op0001"]["high"]), (0, 1))
        self.assertGreater(len(token["fields"]), 8)

        self.assertGreater(len(document["constructors"]), 200)
        add = constructor_named(document, "add")
        self.assertIsNotNone(add)
        semantics = add["semantics"]
        self.assertIn("assign", kinds(semantics))
        self.assertTrue(find_named_call(semantics, "add") or
                        "binary" in kinds(semantics))

    def test_jvm_contexts_macros_and_constructors(self):
        document = self.parse_file(
            BANK / "JVM" / "data" / "languages" / "JVM.slaspec")
        self.assertEqual(document["endian"], "big")
        self.assertEqual(document["alignment"], 1)

        contexts = {context["name"]: context for context in document["contexts"]}
        self.assertIn("switch_ctrl", contexts)
        self.assertTrue(contexts["switch_ctrl"]["fields"])
        self.assertTrue("noflow" in contexts["switch_ctrl"]["flags"] or
                        any("noflow" in field["attributes"]
                            for field in contexts["switch_ctrl"]["fields"]))

        token = token_named(document, "opcode")
        self.assertIsNotNone(token)
        self.assertEqual(token["size"], 8)

        self.assertGreater(len(document["constructors"]), 200)
        self.assertIsNotNone(constructor_named(document, "anewarray"))
        self.assertTrue({"push", "pop"} <=
                        {macro["name"] for macro in document["macros"]})

    #
    # Inline feature coverage
    #
    def test_inline_tokens_contexts_attachments_macros_and_pcode(self):
        document = json.loads(self.query("parse", INLINE, "inline.slaspec", "-"))
        self.assertEqual(document["file"], "inline.slaspec")
        self.assertEqual(document["endian"], "little")
        self.assertEqual(document["alignment"], 2)

        self.assertEqual([space["name"] for space in document["spaces"]],
                         ["ram", "register"])
        self.assertTrue(document["spaces"][0]["default"])
        self.assertTrue(any(varnode["names"] == ["r0", "r1"]
                            for varnode in document["varnodes"]))

        token = token_named(document, "op")
        self.assertIsNotNone(token)
        self.assertEqual(token["size"], 8)
        fields = field_map(token)
        self.assertEqual((fields["op"]["low"], fields["op"]["high"]), (0, 7))
        self.assertEqual((fields["reg"]["low"], fields["reg"]["high"]), (0, 3))
        self.assertEqual((fields["mode"]["low"], fields["mode"]["high"]), (4, 5))
        self.assertTrue(any("signed" in field["attributes"]
                            for field in token["fields"]))

        context = document["contexts"][0]
        self.assertEqual(context["name"], "ctx")
        context_fields = field_map(context)
        self.assertEqual((context_fields["switch_mode"]["low"],
                          context_fields["switch_mode"]["high"]), (0, 1))
        self.assertTrue("noflow" in context["flags"] or
                        any("noflow" in field["attributes"]
                            for field in context["fields"]))

        attachments = {attachment["kind"]: attachment
                       for attachment in document["attachments"]}
        self.assertEqual(set(attachments), {"names", "values", "variables"})
        self.assertEqual(attachments["names"]["names"], ["op"])
        self.assertEqual([value.strip('"') for value in attachments["names"]["values"]],
                         ["one", "two"])
        self.assertEqual(attachments["names"]["valueIsString"], [True, True])
        self.assertEqual(attachments["values"]["valueIsString"], [False, False])
        self.assertTrue(attachments["variables"]["values"])

        self.assertIn("myop", [name for entry in document["pcodeops"]
                               for name in entry["names"]])

        macro = next(item for item in document["macros"]
                     if item["name"] == "addflags")
        self.assertEqual(macro["arguments"], ["a", "b"])
        macro_kinds = kinds(macro["statements"])
        self.assertTrue({"local", "assign", "if", "label", "return"} <= macro_kinds)
        macro_ifs = [node for node in walk(macro["statements"])
                     if node.get("kind") == "if"]
        self.assertTrue(macro_ifs and macro_ifs[0]["target"]["kind"] == "label")
        self.assertTrue(find_named_call(macro["statements"], "myop"))

        constructor = constructor_named(document, "add")
        self.assertIsNotNone(constructor)
        self.assertTrue({"rd", "rs"} <= set(constructor["operands"]))
        pattern_kinds = kinds(constructor["pattern"])
        self.assertTrue({"and", "constraint", "operand"} <= pattern_kinds)
        constraints = [node for node in walk(constructor["pattern"])
                       if node.get("kind") == "constraint"]
        self.assertTrue(any(node["name"] == "op" and node["op"] == "="
                            for node in constraints))

        semantics = constructor["semantics"]
        semantic_kinds = kinds(semantics)
        self.assertTrue({"local", "assign", "if", "label", "export"} <=
                        semantic_kinds)
        self.assertTrue(find_named_call(semantics, "myop"))
        exports = [node for node in walk(semantics) if node.get("kind") == "export"]
        self.assertTrue(exports and exports[0]["value"]["kind"] == "deref")

    #
    # Preprocessing, defines, and failures
    #
    def test_include_resolution_and_defines(self):
        include = self.work / "extra.sinc"
        include.write_text("define token extra (8) e=(0,7);\n", encoding="utf-8")
        source = self.work / "uses_include.slaspec"
        source.write_text('@include "extra.sinc"\ndefine endian=big;\n',
                          encoding="utf-8")
        document = self.parse_file(source)
        self.assertEqual(document["includes"], ["extra.sinc"])
        self.assertIsNotNone(token_named(document, "extra"))

        guarded = self.work / "defines.slaspec"
        guarded.write_text(
            "@ifdef WIDTH\ndefine alignment=$(WIDTH);\n@endif\ndefine endian=little;\n",
            encoding="utf-8",
        )
        with_width = self.parse_file(guarded, "-", "WIDTH=4")
        self.assertEqual(with_width["alignment"], 4)
        self.assertEqual(with_width["defines"]["WIDTH"], "4")
        without_width = self.parse_file(guarded)
        self.assertIsNone(without_width["alignment"])

        expanded = self.query("preprocessFile", guarded, "-", "WIDTH=8")
        self.assertIn("define alignment=8;", expanded)
        self.assertNotIn("@ifdef", expanded)

        empty = self.work / "empty.slaspec"
        empty.write_text("", encoding="utf-8")
        self.assertEqual(self.query("preprocessFile", empty, "-", "-"), "")

    def test_missing_include_and_malformed_input(self):
        missing = self.work / "missing.slaspec"
        missing.write_text('define endian=big;\n@include "nope.sinc"\n',
                           encoding="utf-8")
        self.query("parseFile", missing, "-", "-", error="nope.sinc")

        self.query("parse", 'define space ram type="oops;', "bad.slaspec", "-",
                   error="")


if __name__ == "__main__":
    unittest.main()
