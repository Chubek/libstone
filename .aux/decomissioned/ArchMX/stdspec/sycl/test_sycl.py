"""Selected SYCL SPIR-V records and real device compilation."""

from pathlib import Path
import shutil
import struct
import unittest

from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.runtime import Target
from archml.target_compile import compile_target


HERE = Path(__file__).resolve().parent


class SYCLProfileTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.target = Target(compile_file(HERE / "root.arch"))
        cls.rows = [
            line.split("\t")
            for line in (HERE / "encoding-golden.tsv").read_text().splitlines()
            if line and not line.startswith("#")
        ]

    def test_instruction_and_mixed_stream_round_trip(self):
        self.assertEqual(len(self.rows), 23)
        for encoded, assembly in self.rows:
            with self.subTest(assembly=assembly):
                data = bytes.fromhex(encoded)
                self.assertEqual(self.target.encode(*self.target.assemble(assembly)), data)
                self.assertEqual(self.target.disassemble(data), assembly)
        code = "\n".join(assembly for _, assembly in self.rows)
        blob = b"".join(bytes.fromhex(encoded) for encoded, _ in self.rows)
        self.assertEqual(self.target.assemble_program(code), blob)
        self.assertEqual(self.target.disassemble_program(blob).strip(), code)

    def test_wrong_fixed_fields_rejected(self):
        for data in (
            bytes.fromhex("0e0003000100000002000000"),  # Logical, not Physical64
            bytes.fromhex("0e0003000200000001000000"),  # GLSL450, not OpenCL
            bytes.fromhex("15000400020000002000000001000000"),  # signed
        ):
            with self.subTest(data=data), self.assertRaises(ArchMLError):
                self.target.decode(data)

    @unittest.skipUnless(
        all(shutil.which(x) for x in ("clang++", "llc", "spirv-val")),
        "requires clang++, llc with SPIR-V support, and spirv-val",
    )
    def test_real_sycl_compilation(self):
        # compile_target itself runs spirv-val on the full module.
        data = compile_target("sycl", HERE / "store.cpp")
        self.assertEqual(struct.unpack_from("<I", data)[0], 0x07230203)
        cursor = 20
        records = []
        while cursor < len(data):
            word = struct.unpack_from("<I", data, cursor)[0]
            size = (word >> 16) * 4
            self.assertGreaterEqual(size, 4)
            self.assertLessEqual(cursor + size, len(data))
            records.append(data[cursor:cursor + size])
            cursor += size
        self.assertEqual(cursor, len(data))
        # Compare byte-for-byte records that do not depend on allocation of IDs.
        for record in ("1100020006000000", "1100020004000000",
                       "0e0003000200000002000000", "fd000100", "38000100"):
            self.assertIn(bytes.fromhex(record), records)


if __name__ == "__main__":
    unittest.main()
