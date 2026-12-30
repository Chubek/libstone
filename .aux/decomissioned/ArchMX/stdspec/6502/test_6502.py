"""Selected NMOS 6502 encodings and machine-state semantics."""

from pathlib import Path
import unittest

from archml import database
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.runtime import Target

HERE = Path(__file__).resolve().parent


class MOS6502Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = database.loads(database.dumps(compile_file(HERE / "root.arch")))
        cls.target = Target(cls.db)

    def step(self, assembly, state):
        return self.target.execute_state(*self.target.assemble(assembly), state)

    def test_goldens(self):
        names = set()
        for line in (HERE / "encoding-golden.tsv").read_text().splitlines():
            if not line or line.startswith("#"):
                continue
            encoded, assembly = line.split("\t")
            with self.subTest(assembly=assembly):
                instruction = self.target.assemble(assembly)
                names.add(instruction[0])
                data = bytes.fromhex(encoded)
                self.assertEqual(self.target.encode(*instruction), data)
                self.assertEqual(self.target.decode(data), instruction)
                self.assertEqual(self.target.disassemble(data), assembly)
        self.assertEqual(names, {row["name"] for row in self.db["instructions"]})

    def test_mixed_width_program(self):
        text = "lda #128\ntax\ninx\nsta.zp 255\nlda.abs 255\nnop\n"
        data = bytes.fromhex("a980aae885ffadff00ea")
        self.assertEqual(self.target.assemble_program(text), data)
        self.assertEqual(self.target.disassemble_program(data), text)
        initial = self.target.new_state()
        result = self.target.execute_program_state(data, initial)
        self.assertEqual(result.scalars["A"], 128)
        self.assertEqual(result.scalars["X"], 129)
        self.assertEqual(result.scalars["N"], 1)
        self.assertEqual(result.memories["MainMemory"][255], 128)
        self.assertEqual(initial.memories["MainMemory"][255], 0)
        with self.assertRaisesRegex(ArchMLError, "truncated instruction"):
            self.target.disassemble_program(b"\xea\xad\x34")
        with self.assertRaisesRegex(ArchMLError, "unknown instruction"):
            self.target.disassemble_program(b"\x02")

    def test_index_wrap_and_nz_flags(self):
        for op, register, delta in (
            ("inx", "X", 1), ("dex", "X", -1),
            ("iny", "Y", 1), ("dey", "Y", -1),
        ):
            for value in (0, 1, 0x7f, 0x80, 0xff):
                with self.subTest(op=op, value=value):
                    initial = self.target.new_state(scalars={register: value, "C": 1, "V": 1})
                    result = self.step(op, initial)
                    expected = (value + delta) & 255
                    self.assertEqual(result.scalars[register], expected)
                    self.assertEqual(result.scalars["N"], expected >> 7)
                    self.assertEqual(result.scalars["Z"], int(expected == 0))
                    self.assertEqual((result.scalars["C"], result.scalars["V"]), (1, 1))

    def test_accumulator_shifts_all_values(self):
        for op in ("asl", "lsr", "rol", "ror"):
            for value in range(256):
                for carry in (0, 1):
                    initial = self.target.new_state(scalars={"A": value, "C": carry, "V": 1})
                    result = self.step(f"{op} a", initial).scalars
                    if op == "asl":
                        expected, next_carry = (value << 1) & 255, value >> 7
                    elif op == "lsr":
                        expected, next_carry = value >> 1, value & 1
                    elif op == "rol":
                        expected, next_carry = ((value << 1) | carry) & 255, value >> 7
                    else:
                        expected, next_carry = (value >> 1) | (carry << 7), value & 1
                    self.assertEqual((result["A"], result["C"], result["N"], result["Z"], result["V"]),
                                     (expected, next_carry, expected >> 7, int(expected == 0), 1))

    def test_immediate_compare(self):
        for a in (0, 1, 0x7f, 0x80, 0xff):
            for operand in (0, 1, 0x7f, 0x80, 0xff):
                result = self.step(f"cmp #{operand}", self.target.new_state(
                    scalars={"A": a, "V": 1})).scalars
                diff = (a - operand) & 255
                self.assertEqual((result["A"], result["N"], result["Z"], result["C"], result["V"]),
                                 (a, diff >> 7, int(diff == 0), int(a >= operand), 1))

    def test_zero_page_index_and_absolute_index_wrap(self):
        initial = self.target.new_state(scalars={"A": 0xab, "X": 2})
        stored = self.step("sta.zpx 255, x", initial)
        self.assertEqual(stored.memories["MainMemory"][1], 0xab)
        stored = self.step("sta.absx 65535, x", stored)
        self.assertEqual(stored.memories["MainMemory"][1], 0xab)
        stored.scalars["A"] = 0
        loaded = self.step("lda.zpx 255, x", stored)
        self.assertEqual((loaded.scalars["A"], loaded.scalars["N"]), (0xab, 1))
        loaded = self.step("lda.absx 65535, x", loaded)
        self.assertEqual(loaded.scalars["A"], 0xab)

    def test_stack_wrap_and_unimplemented_semantics(self):
        initial = self.target.new_state(scalars={"S": 0, "A": 0x80, "C": 1})
        pushed = self.step("pha", initial)
        self.assertEqual((pushed.scalars["S"], pushed.memories["MainMemory"][0x100]), (255, 0x80))
        pushed.scalars["A"] = 0
        pulled = self.step("pla", pushed)
        self.assertEqual((pulled.scalars["S"], pulled.scalars["A"], pulled.scalars["N"],
                          pulled.scalars["C"]), (0, 0x80, 1, 1))
        for assembly in ("adc #1", "sbc #1", "bne -2", "jmp.abs 4660", "jsr 4660"):
            with self.subTest(assembly=assembly), self.assertRaisesRegex(ArchMLError, "no executable semantics"):
                self.step(assembly, initial)


if __name__ == "__main__":
    unittest.main()
