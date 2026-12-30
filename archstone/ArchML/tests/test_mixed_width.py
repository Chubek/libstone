"""Mixed-length and wide encodings through the public runtime and C99 APIs."""

import copy
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest

from archml import database
from archml.c99 import generate_codec
from archml.c99_emulator import generate_emulator, generate_emulator_header
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.runtime import Target

ROOT = Path(__file__).resolve().parents[1]


SOURCE = """
architecture Mixed {
    endian = ENDIAN;
    address_width = 16;
    state Acc: bits<16>;
    format Byte: bits<8> { field op: bits<8> @ [7:0]; }
    instruction ONE {
        encoding Byte { op = 0x11; }
        assembly "one";
        semantics { Acc := read_state(Acc) +% 1; }
    }
    format Pair: bits<16> {
        field op: bits<8> @ [OP_PAIR];
        field val: uint<8> @ [VAL_PAIR];
    }
    instruction TWO {
        operands { in val: imm<uint<8>>; }
        encoding Pair { op = 0x22; val = val; }
        assembly "two {val}";
        semantics { Acc := zext<16>(val); }
    }
    format Wide: bits<160> {
        field op: bits<8> @ [OP_WIDE];
        field lead: bits<7> @ [LEAD_WIDE];
        field val: uint<64> @ [VAL_WIDE];
        field tail: bits<81> @ [TAIL_WIDE];
    }
    instruction WIDE {
        operands { in val: imm<uint<64>>; }
        encoding Wide { op = 0x33; lead = 0; val = val; tail = 0; }
        assembly "wide {val}";
    }
}
"""


def source(endian):
    ranges = {
        "little": ("7:0", "15:8", "7:0", "14:8", "78:15", "159:79"),
        "big": ("15:8", "7:0", "159:152", "151:145", "144:81", "80:0"),
    }
    pair, pval, wide, lead, val, tail = ranges[endian]
    return (SOURCE.replace("ENDIAN", endian).replace("OP_PAIR", pair)
            .replace("VAL_PAIR", pval).replace("OP_WIDE", wide)
            .replace("LEAD_WIDE", lead).replace("VAL_WIDE", val)
            .replace("TAIL_WIDE", tail))


class MixedWidth(unittest.TestCase):
    def setUp(self):
        self.tmp = TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)

    def compile(self, text):
        path = self.root / "mixed.arch"
        path.write_text(text, encoding="utf-8")
        return compile_file(path)

    def native(self, db, body):
        cc = shlex.split(os.environ.get("CC", "cc"))
        if not cc or not shutil.which(cc[0]):
            self.skipTest("C compiler unavailable")
        (self.root / "emu.c").write_text(generate_emulator(db, "mix"), encoding="utf-8")
        (self.root / "emu.h").write_text(generate_emulator_header(db, "mix"), encoding="utf-8")
        (self.root / "main.c").write_text(
            '#include "emu.h"\n#include <assert.h>\n#include <stdint.h>\n#include <string.h>\n'
            "int main(void) {\n" + body + "\nreturn 0;\n}\n", encoding="utf-8")
        subprocess.run([*cc, "-std=c99", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "emu.c", "main.c", "-o", "main"], cwd=self.root, check=True)
        subprocess.run([str(self.root / "main")], cwd=self.root, check=True)

    def test_roundtrip_labels_stream_and_generated_emulator(self):
        for endian in ("little", "big"):
            with self.subTest(endian=endian):
                db = self.compile(source(endian))
                target = Target(db)
                program = target.assemble_program("start: one\ntwo end\nend: one\n", base_address=4)
                self.assertEqual(program, bytes([0x11, 0x22, 7, 0x11]))
                self.assertEqual(target.disassemble_program(program), "one\ntwo 7\none\n")
                state = target.execute_program_state(program, target.new_state())
                self.assertEqual(state.scalars["Acc"], 8)
                wide = target.encode("WIDE", {"val": 0xfedcba9876543210})
                self.assertEqual(len(wide), 20)
                self.assertEqual(target.decode(wide), ("WIDE", {"val": 0xfedcba9876543210}))
                self.assertEqual(target.disassemble_program(program + wide),
                                 "one\ntwo 7\none\nwide 18364758544493064720\n")
                with self.assertRaisesRegex(ArchMLError, "truncated"):
                    target.disassemble_program(program + wide[:4])
                with self.assertRaisesRegex(ArchMLError, "unknown instruction"):
                    target.disassemble_program(program + b"\x44")
                octets = ", ".join(str(byte) for byte in wide)
                self.native(db, f"""
    const uint8_t expected[] = {{{octets}}};
    const uint8_t program[] = {{0x11, 0x22, 7, 0x11}};
    const uint8_t truncated[] = {{0x11, 0x22}};
    const uint8_t unknown[] = {{0x44}};
    uint8_t encoded[20] = {{0}};
    uint64_t input[] = {{UINT64_C(0xfedcba9876543210)}}, output[] = {{0}};
    const char *name = 0;
    size_t count = 0, size = 0, consumed = 99;
    struct mix_emu_state state = {{0}};
    assert(mix_encode("WIDE", input, 1, encoded, sizeof encoded, &size) == MIX_OK);
    assert(size == sizeof expected && memcmp(encoded, expected, size) == 0);
    assert(mix_decode(encoded, size, &name, output, 1, &count) == MIX_OK);
    assert(strcmp(name, "WIDE") == 0 && count == 1 && output[0] == input[0]);
    assert(mix_emu_run_state(program, sizeof program, &state, &consumed) == MIX_EMU_OK);
    assert(consumed == sizeof program && state.scalar_Acc == 8);
    assert(mix_emu_run_state(truncated, sizeof truncated, &state, &consumed) == MIX_EMU_TRUNCATED_INSTRUCTION);
    assert(consumed == 1);
    assert(mix_emu_run_state(unknown, sizeof unknown, &state, &consumed) == MIX_EMU_UNKNOWN_INSTRUCTION);
    assert(consumed == 0);
    assert(mix_emu_step_state(expected, sizeof expected, &state) == MIX_EMU_NO_SEMANTICS);
""")

    def test_prefix_conflicts_are_rejected_in_both_entry_points(self):
        for endian in ("little", "big"):
            with self.subTest(endian=endian):
                text = source(endian)
                with self.assertRaisesRegex(ArchMLError, "overlapping encoding prefixes"):
                    self.compile(text.replace("op = 0x22", "op = 0x11"))
                db = self.compile(text)
                broken = copy.deepcopy(db)
                short, long = broken["instructions"][:2]
                long["value"] = ((long["value"] & ~long["mask"])
                                 | (0x11 if endian == "little" else 0x1100))
                for load in (Target, database.dumps, lambda db: database.loads(json.dumps(db))):
                    with self.assertRaisesRegex(ArchMLError, "overlapping encoding prefixes"):
                        load(broken)

    def test_database_checks_field_geometry_for_all_operands(self):
        for change, message in (
            ({"value": 0x0122}, "sets bits outside its mask"),
            ({"fields": []}, "encoding field for every operand"),
            ({"fields": [{"operand": "val", "width": 8, "lsb": 16}]},
             "outside the instruction encoding"),
            ({"fields": [{"operand": "val", "width": 8, "lsb": 0}]}, "overlaps"),
            ({"mask": 0xFE}, "do not cover its entire encoding"),
        ):
            with self.subTest(change=change):
                db = self.compile(source("little"))
                db["instructions"][1].update(change)
                for load in (database.dumps, lambda obj: database.loads(json.dumps(obj))):
                    with self.assertRaisesRegex(ArchMLError, message):
                        load(db)

    def test_wide_operand_is_explicitly_rejected_by_c99(self):
        db = self.compile(source("little"))
        wide = next(row for row in db["instructions"] if row["name"] == "WIDE")
        wide["operands"][0]["width"] = 65
        wide["fields"][0]["width"] = 65
        # Preserve a valid full-cover layout by freeing the extra fixed bit.
        wide["mask"] &= ~(1 << 79)
        with self.assertRaisesRegex(ArchMLError, "operand widths of up to 64 bits"):
            generate_codec(db)

    def test_real_6502_c99_mixed_stream(self):
        db = compile_file(ROOT / "stdspec" / "6502" / "root.arch")
        self.native(db, """
    const uint8_t code[] = {0xa9, 0x80, 0xaa, 0xe8, 0x85, 0xff, 0xad, 0xff, 0, 0xea};
    uint8_t memory[65536] = {0};
    struct mix_emu_state state = {0};
    size_t consumed = 0;
    state.memory_MainMemory = memory;
    assert(mix_emu_run_state(code, sizeof code, &state, &consumed) == MIX_EMU_OK);
    assert(consumed == sizeof code && state.scalar_A == 128 && state.scalar_X == 129);
    assert(state.scalar_N == 1 && memory[255] == 128);
    assert(mix_emu_run_state(code, 8, &state, &consumed) == MIX_EMU_TRUNCATED_INSTRUCTION);
    assert(consumed == 6);
""")

    def test_real_xtensa_c99_mixed_stream(self):
        db = compile_file(ROOT / "stdspec" / "xtensa" / "root.arch")
        self.native(db, """
    const uint8_t code[] = {0x12, 0xc0, 0xff, 0x1a, 0x21, 0x3d, 0x02,
                            0xf0, 0x20, 0x00, 0x3d, 0xf0};
    uint64_t regs[16] = {0};
    uint8_t memory[65536] = {0};
    struct mix_emu_state state = {0};
    size_t consumed = 0;
    state.registers = regs;
    state.memory_MainMemory = memory;
    assert(mix_emu_run_state(code, sizeof code, &state, &consumed) == MIX_EMU_OK);
    assert(consumed == sizeof code && regs[1] == UINT64_C(0xffffffff));
    assert(regs[2] == UINT64_C(0xfffffffe) && regs[3] == regs[2]);
    assert(mix_emu_run_state(code, sizeof code - 1, &state, &consumed) == MIX_EMU_TRUNCATED_INSTRUCTION);
    assert(consumed == sizeof code - 2);
""")


if __name__ == "__main__":
    unittest.main()
