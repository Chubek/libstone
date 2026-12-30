"""Xtensa mixed-width encoding and execution checks."""

from pathlib import Path
import unittest

from archml import database
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.runtime import Target

HERE = Path(__file__).resolve().parent


class XtensaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = database.loads(database.dumps(compile_file(HERE / "root.arch")))
        cls.target = Target(cls.db)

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

    def test_mixed_width_program_and_alias(self):
        source = "addi a1, a0, -1\nadd.n a2, a1, a1\nmov.n a3, a2\nnop\nnop.n\n"
        data = bytes.fromhex("12c0ff1a213d02f020003df0")
        self.assertEqual(self.target.assemble_program(source), data)
        self.assertEqual(self.target.disassemble_program(data), source)
        result = self.target.execute_program_state(data, self.target.new_state())
        self.assertEqual(result.registers[:4], [0, 0xffffffff, 0xfffffffe, 0xfffffffe])
        self.assertEqual(self.target.assemble("add sp, a1, a3"),
                         self.target.assemble("add a1, a1, a3"))
        with self.assertRaisesRegex(ArchMLError, "truncated instruction"):
            self.target.disassemble_program(data + b"\x3d")
        with self.assertRaisesRegex(ArchMLError, "unknown instruction"):
            self.target.disassemble_program(b"\x0f\x00\x00")

    def test_arithmetic_edge_cases(self):
        values = (0, 1, 2, 0x7fffffff, 0x80000000, 0xffffffff, 0xa5a5a5a5)
        operations = {
            "add": lambda a, b: a + b,
            "sub": lambda a, b: a - b,
            "and": lambda a, b: a & b,
            "or": lambda a, b: a | b,
            "xor": lambda a, b: a ^ b,
            "addx2": lambda a, b: (a << 1) + b,
            "addx4": lambda a, b: (a << 2) + b,
            "addx8": lambda a, b: (a << 3) + b,
            "subx2": lambda a, b: (a << 1) - b,
            "subx4": lambda a, b: (a << 2) - b,
            "subx8": lambda a, b: (a << 3) - b,
            "add.n": lambda a, b: a + b,
        }
        for op, reference in operations.items():
            for lhs in values:
                for rhs in values:
                    registers = [0] * 16
                    registers[2], registers[3] = lhs, rhs
                    name, operands = self.target.assemble(f"{op} a2, a2, a3")
                    result = self.target.execute(name, operands, registers)
                    self.assertEqual(result[2], reference(lhs, rhs) & 0xffffffff,
                                     (op, lhs, rhs))
                    self.assertEqual(result[3], rhs)
                    self.assertEqual(registers[2], lhs)

    def test_immediate_abs_and_shift(self):
        for value in (0, 1, 0x7fffffff, 0x80000000, 0xffffffff):
            registers = [0] * 16
            registers[1] = value
            for assembly, expected in (
                ("abs a0, a1", abs(value if value < 0x80000000 else value - 2**32) & 0xffffffff),
                ("neg a0, a1", -value & 0xffffffff),
                ("addi a0, a1, -128", (value - 128) & 0xffffffff),
                ("addi a0, a1, 127", (value + 127) & 0xffffffff),
                ("srli a0, a1, 15", value >> 15),
            ):
                with self.subTest(value=value, assembly=assembly):
                    self.assertEqual(self.target.execute(*self.target.assemble(assembly), registers)[0], expected)

    def test_memory_and_missing_semantics(self):
        registers = [0] * 16
        registers[2], registers[3] = 0x1234, 0x112233a5
        initial = self.target.new_state(registers=registers)
        stored = self.target.execute_state(*self.target.assemble("s8i a3, a2, 255"), initial)
        self.assertEqual(stored.memories["MainMemory"][0x1333], 0xa5)
        loaded = self.target.execute_state(*self.target.assemble("l8ui a0, a2, 255"), stored)
        self.assertEqual(loaded.registers[0], 0xa5)
        self.assertEqual(initial.memories["MainMemory"][0x1333], 0)
        initial.registers[2] = 0xffff
        with self.assertRaises(ArchMLError):
            self.target.execute_state(*self.target.assemble("l8ui a0, a2, 1"), initial)
        for asm in ("beqz a0, 0", "j -4", "jx a0", "callx0 a7", "ret", "ret.n"):
            with self.subTest(asm=asm), self.assertRaisesRegex(ArchMLError, "no executable semantics"):
                self.target.execute_state(*self.target.assemble(asm), initial)

    def test_feature_gates(self):
        target = Target(compile_file(HERE / "root.arch", features=[]))
        for asm in ("add.n a2, a1, a3", "mov.n a15, a1", "nop.n", "ret.n",
                    "abs a0, a1", "addx2 a2, a1, a3"):
            with self.subTest(asm=asm), self.assertRaises(ArchMLError):
                target.assemble(asm)
        self.assertEqual(target.encode(*target.assemble("add a2, a1, a3")).hex(), "302180")


if __name__ == "__main__":
    unittest.main()
