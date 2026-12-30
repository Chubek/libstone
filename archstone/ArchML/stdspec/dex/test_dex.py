"""Dalvik instruction-format vectors and variable-length payload tests."""

from pathlib import Path
import unittest

from archml import database
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.runtime import Target

from stdspec.dex.payloads import (
    FillArrayData,
    PackedSwitch,
    SparseSwitch,
    decode_payload,
    encode_payload,
)


ROOT = Path(__file__).with_name("root.arch")


class DexTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = database.loads(database.dumps(compile_file(ROOT)))
        cls.target = Target(cls.db)

    def test_golden_instruction_formats(self):
        vectors = ROOT.with_name("encoding-golden.tsv").read_text(encoding="ascii")
        for line in vectors.splitlines():
            if not line or line.startswith("#"):
                continue
            golden, assembly = line.split("\t")
            with self.subTest(assembly=assembly):
                raw = bytes.fromhex(golden)
                name, operands = self.target.assemble(assembly)
                self.assertEqual(self.target.encode(name, operands), raw)
                self.assertEqual(self.target.decode(raw), (name, operands))
                self.assertEqual(self.target.disassemble(raw), assembly)

    def test_all_standard_opcodes_and_version_profiles(self):
        unused = {*range(0x3E, 0x44), 0x73, 0x79, 0x7A, *range(0xE3, 0xFA)}
        base = set(range(0xFA)) - unused
        for version, features, expected in (
            ("035/037", [], base),
            ("038", ["Dex038"], base | set(range(0xFA, 0xFE))),
            ("039", None, set(range(256)) - unused),
        ):
            with self.subTest(version=version):
                db = self.db if features is None else compile_file(ROOT, features=features)
                rows = db["instructions"]
                self.assertEqual(len(rows), len(expected))
                self.assertEqual({row["value"] & 0xFF for row in rows}, expected)
                target = self.target if features is None else Target(db)
                for row in rows:
                    wire = row["value"].to_bytes(row["width"] // 8, "little")
                    name, operands = target.assemble(target.disassemble(wire))
                    self.assertEqual(name, row["name"])
                    self.assertEqual(target.encode(name, operands), wire)
                for opcode in set(range(256)) - expected:
                    with self.assertRaises(ArchMLError):
                        target.disassemble_program(bytes([opcode, 0]) + bytes(8))
        with self.assertRaisesRegex(ArchMLError, "requires enabled feature"):
            compile_file(ROOT, features=["Dex039"])

    def test_encoding_constraints(self):
        for text in (
            "move v16, v0",
            "move/from16 v256, v0",
            "move/16 v65536, v0",
            "const/4 v0, 8",
            "goto -129",
            "iget v0, v1, field@65536",
            "invoke-static/range 256, v0, meth@0",
        ):
            with self.subTest(text=text), self.assertRaises(ArchMLError):
                self.target.assemble_program(text)
        for raw in ("00 01", "00 02", "00 03", "0e 01", "29 01 00 01", "03 01 00 00 00 00"):
            with self.subTest(raw=raw), self.assertRaises(ArchMLError):
                self.target.decode(bytes.fromhex(raw))

    def test_linear_program_and_execution(self):
        assembly = (
            "const/high16 v255, -32768\n"
            "move/from16 v0, v255\n"
            "const/4 v1, -1\n"
            "shr-int v2, v0, v1\n"
            "ushr-int/lit8 v3, v0, -1\n"
            "shl-int/lit8 v4, v3, 33\n"
            "rsub-int v5, v4, -1\n"
            "add-int/2addr v5, v4\n"
            "add-int/lit8 v6, v5, 1\n"
            "int-to-byte v7, v5\n"
            "int-to-char v8, v5\n"
            "int-to-short v9, v0\n"
            "nop\n"
        )
        raw = self.target.assemble_program(assembly)
        self.assertEqual(self.target.disassemble_program(raw), assembly)
        before = self.target.new_state()
        after = self.target.execute_program_state(raw, before)
        self.assertEqual(
            after.registers[:10],
            [0x80000000, 0xFFFFFFFF, 0xFFFFFFFF, 1, 2, 0xFFFFFFFF, 0, 0xFFFFFFFF, 0xFFFF, 0],
        )
        self.assertEqual(after.registers[255], 0x80000000)
        self.assertFalse(any(before.registers))
        for text in ("goto/32 0", "add-long v1, v2, v3", "div-int v1, v2, v3", "return-void"):
            with self.subTest(text=text), self.assertRaisesRegex(ArchMLError, "no executable semantics"):
                name, operands = self.target.assemble(text)
                self.target.execute_state(name, operands, before)


class PayloadTests(unittest.TestCase):
    def test_golden_payloads_with_method_offsets(self):
        cases = (
            ("00 01 02 00 fe ff ff ff ff ff ff ff 78 56 34 12",
             PackedSwitch(-2, (-1, 0x12345678))),
            ("00 02 02 00 00 00 00 80 ff ff ff 7f 01 00 00 00 ff ff ff ff",
             SparseSwitch((-(1 << 31), (1 << 31) - 1), (1, -1))),
            ("00 03 01 00 03 00 00 00 aa bb cc 00", FillArrayData(1, b"\xaa\xbb\xcc")),
            ("00 03 01 00 01 00 00 00 91 5a", FillArrayData(1, b"\x91", 0x5A)),
            ("00 03 04 00 01 00 00 00 78 56 34 12", FillArrayData(4, bytes.fromhex("78 56 34 12"))),
            ("00 01 00 00 00 00 00 00", PackedSwitch(0, ())),
            ("00 02 00 00", SparseSwitch((), ())),
            ("00 03 08 00 00 00 00 00", FillArrayData(8, b"")),
        )
        for golden, payload in cases:
            with self.subTest(payload=payload):
                raw = bytes.fromhex(golden)
                self.assertEqual(encode_payload(payload, offset=4), raw)
                self.assertEqual(decode_payload(bytes(4) + raw + bytes(2), offset=4),
                                 (payload, 4 + len(raw)))
                for length in range(len(raw)):
                    with self.assertRaisesRegex(ArchMLError, "truncated"):
                        decode_payload(raw[:length])

    def test_rejects_malformed_payloads(self):
        for raw in (
            "00 00 00 00",                              # not a payload
            "00 01 02 00 ff ff ff 7f 00 00 00 00 00 00 00 00",
            "00 02 02 00 01 00 00 00 01 00 00 00 00 00 00 00 00 00 00 00",
            "00 03 03 00 00 00 00 00",                  # unsupported element width
            "00 03 08 00 ff ff ff ff",                  # huge count without data
        ):
            with self.subTest(raw=raw), self.assertRaises(ArchMLError):
                decode_payload(bytes.fromhex(raw))
        for payload in (
            PackedSwitch((1 << 31) - 1, (0, 1)),
            PackedSwitch(0, (1 << 31,)),
            SparseSwitch((1,), ()),
            SparseSwitch((2, 1), (0, 0)),
            FillArrayData(0, b""),
            FillArrayData(2, b"x"),
            FillArrayData(2, b"xy", 1),
        ):
            with self.subTest(payload=payload), self.assertRaises(ArchMLError):
                encode_payload(payload)
        with self.assertRaisesRegex(ArchMLError, "four-byte aligned"):
            decode_payload(bytes.fromhex("00 00 00 02 00 00"), offset=2)
        with self.assertRaisesRegex(ArchMLError, "four-byte aligned"):
            encode_payload(SparseSwitch((), ()), offset=2)


if __name__ == "__main__":
    unittest.main()
