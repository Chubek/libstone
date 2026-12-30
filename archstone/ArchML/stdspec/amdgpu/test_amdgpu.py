"""GFX1030 scalar codec and modeled SCC effects."""

from pathlib import Path
import unittest

from archon.compiler import compile_file
from archon.diagnostics import ArchonError
from archon.runtime import Target


HERE = Path(__file__).resolve().parent
MASK = (1 << 32) - 1


class AMDGPUScalarTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.target = Target(compile_file(HERE / "root.arch"))

    def test_golden_encodings(self):
        with (HERE / "encoding-golden.tsv").open() as fixture:
            for line in fixture:
                if line.startswith("#"):
                    continue
                hex_bytes, assembly = line.rstrip("\n").split("\t")
                with self.subTest(assembly=assembly):
                    data = bytes.fromhex(hex_bytes)
                    instruction = self.target.assemble(assembly)
                    self.assertEqual(self.target.encode(*instruction), data)
                    self.assertEqual(self.target.decode(data), instruction)
                    self.assertEqual(self.target.disassemble(data), assembly)

    def test_register_and_scc_effects(self):
        for assembly, lhs, rhs, scc, result, result_scc in (
            ("s_mov_b32 s2, s1", 0x80000000, 0, 1, 0x80000000, 1),
            ("s_movk_i32 s2, -32768", 0, 0, 1, 0xFFFF8000, 1),
            ("s_add_u32 s2, s1, s2", MASK, 1, 0, 0, 1),
            ("s_add_u32 s2, s1, s2", 7, 4, 1, 11, 0),
            ("s_sub_u32 s2, s1, s2", 0, 1, 0, MASK, 1),
            ("s_sub_u32 s2, s1, s2", 7, 4, 1, 3, 0),
            ("s_addc_u32 s2, s1, s2", MASK, 0, 1, 0, 1),
            ("s_addc_u32 s2, s1, s2", MASK, 0, 0, MASK, 0),
            ("s_subb_u32 s2, s1, s2", 0, MASK, 1, 0, 1),
            ("s_subb_u32 s2, s1, s2", 4, 2, 1, 1, 0),
            ("s_mul_i32 s2, s1, s2", MASK, 2, 1, MASK - 1, 1),
        ):
            with self.subTest(assembly=assembly, lhs=lhs, rhs=rhs, scc=scc):
                initial = self.target.new_state(
                    registers=[0, lhs, rhs] + [0] * 103, scalars={"SCC": scc}
                )
                final = self.target.execute_state(*self.target.assemble(assembly), initial)
                self.assertEqual(final.registers, [0, lhs, result] + [0] * 103)
                self.assertEqual(final.scalars, {"SCC": result_scc})

    def test_rejects_unmodeled_operands(self):
        for assembly, hex_bytes in (
            ("s_mov_b32 s0, 0", "800380be"),
            ("s_mov_b32 s0, vcc_lo", "6a0380be"),
            ("s_mov_b32 s0, src_scc", "fd0380be"),
            ("s_nop 16", "100080bf"),
            ("s_endpgm 1", "010081bf"),
        ):
            with self.subTest(assembly=assembly):
                with self.assertRaises(ArchonError):
                    self.target.assemble(assembly)
                with self.assertRaises(ArchonError):
                    self.target.decode(bytes.fromhex(hex_bytes))

    def test_control_and_unmodeled_scc_effects_are_encoding_only(self):
        for assembly in ("s_not_b32 s7, s3", "s_nop 0", "s_endpgm"):
            with self.subTest(assembly=assembly), self.assertRaises(ArchonError):
                self.target.execute_state(*self.target.assemble(assembly), self.target.new_state())


if __name__ == "__main__":
    unittest.main()
