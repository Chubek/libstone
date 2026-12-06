"""Assemble SLEIGH text through the generated std.Sleigh companion."""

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
LIBDIR = os.getenv("LLSYNTH_SLEIGH_LIBDIR") or os.getenv("LLSYNTH_NATIVE_LIBDIR")
LIBRARY = "libllsynth_sleigh.so"

SOURCE = r'''.language "SleighAssemble"
.import std.Sleigh as SLEIGH
.skip /[\r\n]+/
.token LINE: String = /[^\r\n]+/
.rule Start
'syntax: query:LINE first:LINE second:LINE third:LINE fourth:LINE assembly:LINE EOF
'semantics:
if $query == "version" { return SLEIGH:version(); }
if $query == "assemble" { return SLEIGH:assemble($first, $second, $third, $fourth, $assembly); }
if $query == "assembleFile" { return SLEIGH:assembleFile($first, $second, $third, $assembly); }
return "unknown";
.end
'''

# A small RISC-V-shaped model with xN register names.  It exercises token
# fields, attachments, signed immediates, and a fully specified 32-bit
# encoding without depending on the larger bank specification.
RV_X = (
    'define endian=little; define alignment=4; '
    'define space ram type=ram_space size=4 default; '
    'define space register type=register_space size=4; '
    'define register offset=0x100 size=4 [ '
    'x0 x1 x2 x3 x4 x5 x6 x7 x8 x9 x10 x11 x12 x13 x14 x15 '
    'x16 x17 x18 x19 x20 x21 x22 x23 x24 x25 x26 x27 x28 x29 x30 x31 ]; '
    'define token instr (32) opcode=(0,6) rd=(7,11) funct3=(12,14) '
    'rs1=(15,19) rs2=(20,24) funct7=(25,31) imm=(20,31) signed; '
    'attach variables [ rd rs1 rs2 ] [ '
    'x0 x1 x2 x3 x4 x5 x6 x7 x8 x9 x10 x11 x12 x13 x14 x15 '
    'x16 x17 x18 x19 x20 x21 x22 x23 x24 x25 x26 x27 x28 x29 x30 x31 ]; '
    ':add rd,rs1,rs2 is rd & rs1 & rs2 & opcode=0x33 & funct3=0 '
    '& funct7=0 { } '
    ':addi rd,rs1,imm is rd & rs1 & imm & opcode=0x13 & funct3=0 { }'
)

AMBIGUOUS = (
    'define endian=little; define token t (8) a=(0,3) b=(4,7); '
    ':foo a is a & b=0x1 { } '
    ':foo a is a & b=0x2 { }'
)

NAMES = (
    'define endian=big; define token t (16) endian=little f=(0,7) g=(8,15); '
    'attach names [ f ] [ "one" "two" ]; '
    ':foo f is f & g=0x7 { }'
)

VALUES = (
    'define endian=little; define token t (8) f=(0,7); '
    'attach values [ f ] [ 5 9 ]; '
    ':foo f is f { }'
)

BIG_TOKEN = (
    'define endian=big; define token t (16) op=(0,15); '
    ':nop is op=0x1234 { }'
)

LITTLE_TOKEN = (
    'define endian=big; define token t (16) endian=little op=(0,15); '
    ':nop is op=0x1234 { }'
)

WITH_CONTEXT = (
    'define endian=little; define space ram type=ram_space size=1 default; '
    'define token t (8) op=(0,7); define context ctx mode=(0,7); '
    'with ctx: mode=0x1 { :foo is op=0x1 { } }'
)


def bytes_of(report):
    return bytes(report["bytes"])


class SLEIGHAssembleImports(unittest.TestCase):
    def test_module_without_native_library_at_generation(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            spec = work / "sleigh.llsynth"
            spec.write_text(SOURCE, encoding="utf-8")
            subprocess.run(
                ["perl", DRIVER, "--mode=interpret", "--manifest", "deps.json",
                 "-o", "tool.py", spec], cwd=work, check=True,
                capture_output=True, text=True, timeout=30,
            )
            dependencies = json.loads((work / "deps.json").read_text())["dependencies"]
            self.assertIn(str(LLS / "stdlib" / "Sleigh.llsynth"),
                          [entry["path"] for entry in dependencies])


@unittest.skipUnless(LIBDIR, "set LLSYNTH_SLEIGH_LIBDIR to the built SLEIGH companion")
class SLEIGHAssembleNative(unittest.TestCase):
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

        cls.library = ctypes.CDLL(str(cls.libdir / LIBRARY))
        cls.library.llsynth_sleigh_assemble_file.restype = ctypes.c_char_p
        cls.library.llsynth_sleigh_assemble_file.argtypes = [ctypes.c_char_p] * 4
        cls.library.llsynth_sleigh_error.restype = ctypes.c_char_p
        cls.library.llsynth_sleigh_parse_file.restype = ctypes.c_char_p
        cls.library.llsynth_sleigh_parse_file.argtypes = [ctypes.c_char_p] * 3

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
                self.assertIn("Assemble", result.stderr)
                self.assertIn(error, result.stderr)
            results.append(result.stdout.strip())
        self.assertTrue(all(reply == results[0] for reply in results))
        return results[0]

    def assemble(self, source, text, filename="inline.slaspec"):
        return json.loads(self.query("assemble", source, filename, "-", "-", text))

    def assemble_file(self, path, text):
        return json.loads(self.query("assembleFile", path, "-", "-", "-", text))

    def native_error(self, path, text):
        result = self.library.llsynth_sleigh_assemble_file(
            str(path).encode(), b"", b"", text.encode())
        self.assertEqual(result, b"")
        return self.library.llsynth_sleigh_error().decode()

    def native_assemble_file(self, path, text):
        result = self.library.llsynth_sleigh_assemble_file(
            str(path).encode(), b"", b"", text.encode())
        self.assertTrue(result, self.library.llsynth_sleigh_error().decode())
        return json.loads(result.decode())

    #
    # RISC-V
    #
    def test_riscv_add_and_addi(self):
        report = self.assemble(RV_X, "add x1, x2, x3")
        self.assertEqual(bytes_of(report), bytes.fromhex("b3003100"))
        self.assertEqual(report["hex"], "b3003100")
        self.assertEqual(report["instructions"][0]["mnemonic"], "add")
        self.assertEqual(report["instructions"][0]["fields"]["rd"], 1)
        self.assertEqual(report["instructions"][0]["fields"]["rs1"], 2)
        self.assertEqual(report["instructions"][0]["fields"]["rs2"], 3)

        report = self.assemble(RV_X, "addi x1, x2, -1")
        self.assertEqual(bytes_of(report), bytes.fromhex("9300f1ff"))
        self.assertEqual(report["instructions"][0]["fields"]["imm"], -1)

        bank = BANK / "RISCV" / "data" / "languages" / "riscv.lp64d.slaspec"
        report = self.assemble_file(bank, "add ra, sp, gp")
        self.assertEqual(bytes_of(report), bytes.fromhex("b3003100"))
        report = self.assemble_file(bank, "addi ra, sp, -1")
        self.assertEqual(bytes_of(report), bytes.fromhex("9300f1ff"))

    #
    # Toy and 6502
    #
    def test_toy_and_6502_bytes(self):
        toy = BANK / "Toy" / "data" / "languages" / "toy_be.slaspec"
        self.assertEqual(bytes_of(self.assemble_file(toy, "add r1, r2")),
                         bytes.fromhex("c012"))
        self.assertEqual(bytes_of(self.assemble_file(toy, "mov r3, r4")),
                         bytes.fromhex("df34"))
        self.assertEqual(bytes_of(self.assemble_file(toy, "ret")),
                         bytes.fromhex("f400"))

        m6502 = BANK / "6502" / "data" / "languages" / "6502.slaspec"
        self.assertEqual(bytes_of(self.assemble_file(m6502, "NOP")),
                         bytes.fromhex("ea"))
        self.assertEqual(bytes_of(self.assemble_file(m6502, "BRK")),
                         bytes.fromhex("00"))
        self.assertEqual(bytes_of(self.assemble_file(m6502, "LDA #$10")),
                         bytes.fromhex("a910"))
        self.assertEqual(bytes_of(self.assemble_file(m6502, "ADC #$10")),
                         bytes.fromhex("6910"))
        self.assertEqual(bytes_of(self.assemble_file(m6502, "LDA $1234")),
                         bytes.fromhex("ad3412"))
        # Zero page is preferred over absolute when both fit.
        self.assertEqual(bytes_of(self.assemble_file(m6502, "LDA $10")),
                         bytes.fromhex("a510"))

    def test_hc05_immediate_and_direct(self):
        # Regression: the OP1 subtable has both `iopr8i` and `opr8a_8`
        # entries, so the optional `#` must disambiguate them.  This also
        # exercises the by-value subtable spelling that previously dangled
        # when the parent context was reassigned.
        hc05 = BANK / "HCS08" / "data" / "languages" / "HC05.slaspec"
        report = self.assemble_file(hc05, "LDA #$10")
        self.assertEqual(bytes_of(report), bytes.fromhex("a610"))
        self.assertEqual(report["instructions"][0]["mnemonic"], "LDA")
        self.assertEqual(bytes_of(self.assemble_file(hc05, "LDA $10")),
                         bytes.fromhex("b610"))
        self.assertEqual(bytes_of(self.assemble_file(hc05, "LDA $1234")),
                         bytes.fromhex("c61234"))

    def test_inline_attachments_and_token_endian(self):
        self.assertEqual(bytes_of(self.assemble(NAMES, "foo two")),
                         bytes.fromhex("0107"))
        self.assertEqual(bytes_of(self.assemble(VALUES, "foo 9")),
                         bytes.fromhex("01"))
        self.assertEqual(bytes_of(self.assemble(BIG_TOKEN, "nop")),
                         bytes.fromhex("1234"))
        self.assertEqual(bytes_of(self.assemble(LITTLE_TOKEN, "nop")),
                         bytes.fromhex("3412"))
        self.assertEqual(bytes_of(self.assemble(WITH_CONTEXT, "foo")),
                         bytes.fromhex("01"))

    #
    # Diagnostics
    #
    def test_diagnostics(self):
        self.query("assemble", RV_X, "inline.slaspec", "-", "-",
                   "add q1, x2, x3", error="q1")
        self.query("assemble", RV_X, "inline.slaspec", "-", "-",
                   "addi x1, x2, 5000", error="does not fit")
        self.query("assemble", RV_X, "inline.slaspec", "-", "-",
                   "foo x1", error="no constructor matches")
        self.query("assemble", RV_X, "inline.slaspec", "-", "-",
                   "add x1, (x2", error="unbalanced")
        self.query("assemble", RV_X, "inline.slaspec", "-", "-",
                   ".text", error="directives")
        self.query("assemble", AMBIGUOUS, "inline.slaspec", "-", "-",
                   "foo 1", error="ambiguous")

    #
    # Multi-line input, offsets, comments and hex
    #
    def test_multiline_offsets_and_hex(self):
        bank = BANK / "RISCV" / "data" / "languages" / "riscv.lp64d.slaspec"
        text = ("# a comment\n"
                "add ra, sp, gp\n"
                "\n"
                "   \n"
                "addi ra, sp, -1\n"
                "// trailing comment\n")
        report = self.native_assemble_file(bank, text)
        self.assertEqual(report["input"], text)
        self.assertEqual(bytes_of(report), bytes.fromhex("b30031009300f1ff"))
        self.assertEqual(report["hex"], "b30031009300f1ff")
        self.assertEqual([(item["offset"], item["size"])
                          for item in report["instructions"]],
                         [(0, 4), (4, 4)])

        error = self.native_error(bank, "add ra, sp, gp\nfoo ra\n")
        self.assertIn("input.s:2:", error)
        self.assertIn("no constructor matches", error)

    #
    # Informational sweep of the reference banks
    #
    def test_constructor_capability_sweep(self):
        specs = [
            BANK / "Toy" / "data" / "languages" / "toy_be.slaspec",
            BANK / "6502" / "data" / "languages" / "6502.slaspec",
            BANK / "RISCV" / "data" / "languages" / "riscv.lp64d.slaspec",
        ]
        lines = []
        for path in specs:
            result = self.library.llsynth_sleigh_parse_file(
                str(path).encode(), b"", b"")
            self.assertTrue(result, self.library.llsynth_sleigh_error().decode())
            document = json.loads(result.decode())
            constructors = document.get("constructors") or []
            tableless = [c for c in constructors if not c.get("table")]
            displayed = [c for c in tableless
                         if c.get("display") and c.get("pattern")]
            usable = [c for c in displayed if not c.get("unimpl")]
            zero_operand = [c for c in usable if not c.get("operands")]
            encoded = 0
            for constructor in zero_operand[:40]:
                result = self.library.llsynth_sleigh_assemble_file(
                    str(path).encode(), b"", b"",
                    constructor["display"].encode())
                if result:
                    encoded += 1
            lines.append(
                f"{path.parent.parent.parent.name}: constructors={len(constructors)} "
                f"tableless={len(tableless)} displayed={len(displayed)} "
                f"eligible={len(usable)} zero-operand={len(zero_operand)} "
                f"zero-operand-encoded={encoded}/{min(len(zero_operand), 40)}")
        print("\nSLEIGH assembler constructor sweep:\n  " + "\n  ".join(lines))
        self.assertTrue(lines)


if __name__ == "__main__":
    unittest.main()
