"""SPIR-V raw instruction codec golden and mixed-width integration tests."""

import ctypes
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from archml import database
from archml.c99 import generate_codec
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from archml.runtime import Target

HERE = Path(__file__).resolve().parent


class SPIRVTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = database.loads(database.dumps(compile_file(HERE / "root.arch")))
        cls.target = Target(cls.db)
        cls.vectors = [
            (bytes.fromhex(data), text)
            for line in (HERE / "encoding-golden.tsv").read_text(encoding="ascii").splitlines()
            if line and not line.startswith("#")
            for data, text in [line.split("\t")]
        ]

    def test_golden_round_trip(self):
        self.assertEqual(len(self.vectors), 70)
        self.assertEqual({len(data) for data, _ in self.vectors}, {4, 8, 12, 16, 20, 24})
        self.assertEqual({name for name, _ in map(self.target.assemble,
                                                  (text for _, text in self.vectors))},
                         {inst["name"] for inst in self.db["instructions"]})
        for data, assembly in self.vectors:
            with self.subTest(assembly=assembly):
                name, operands = self.target.assemble(assembly)
                self.assertEqual(self.target.encode(name, operands), data)
                self.assertEqual(self.target.decode(data), (name, operands))
                self.assertEqual(self.target.disassemble(data), assembly)

    def test_mixed_raw_stream(self):
        stream = b"".join(data for data, _ in self.vectors)
        source = "".join(text + "\n" for _, text in self.vectors)
        self.assertEqual(self.target.assemble_program(source), stream)
        self.assertEqual(self.target.disassemble_program(stream), source)
        with self.assertRaises(ArchMLError):
            self.target.disassemble_program(stream[:-1])
        for bad in (bytes.fromhex("00000000"), bytes.fromhex("ffff0100"),
                    bytes.fromhex("80000400070000003500000001010000")):
            with self.subTest(data=bad.hex()), self.assertRaises(ArchMLError):
                self.target.disassemble_program(bad)

    def test_operand_boundaries_and_no_execution(self):
        name, values = self.target.assemble("OpIAdd %0 %4294967295 %1 %2")
        self.assertEqual(self.target.decode(self.target.encode(name, values)), (name, values))
        for asm in ("OpIAdd %4294967296 %1 %2 %3", "OpIAdd %-1 %1 %2 %3",
                    "OpIAdd %1 %2 %3", "OpMemoryModel Logical OpenCL"):
            with self.subTest(asm=asm), self.assertRaises(ArchMLError):
                self.target.assemble(asm)
        with self.assertRaises(ArchMLError):
            self.target.execute_state(name, values, self.target.new_state())

    @unittest.skipUnless(shutil.which("spirv-as") and shutil.which("spirv-val"),
                         "SPIR-V Tools unavailable")
    def test_external_validated_opencl_module(self):
        source = """OpCapability Addresses
OpCapability Kernel
OpCapability Linkage
OpMemoryModel Physical64 OpenCL
%1 = OpTypeVoid
%2 = OpTypeFunction %1
%3 = OpFunction %1 None %2
%4 = OpLabel
OpReturn
OpFunctionEnd
"""
        raw_source = """OpCapability 4
OpCapability 6
OpCapability 5
OpMemoryModel 2 2
OpTypeVoid %1
OpTypeFunction %2 %1
OpFunction %1 %3 0 %2
OpLabel %4
OpReturn
OpFunctionEnd
"""
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            (path / "module.s").write_text(source, encoding="ascii")
            module = path / "module.spv"
            subprocess.run(["spirv-as", "--target-env", "spv1.0", "--preserve-numeric-ids",
                            str(path / "module.s"), "-o", str(module)], check=True)
            subprocess.run(["spirv-val", "--target-env", "spv1.0", str(module)], check=True)
            self.assertEqual(self.target.assemble_program(raw_source), module.read_bytes()[20:])

    @unittest.skipUnless(shutil.which("cc"), "C compiler unavailable")
    def test_generated_c99_codec(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp)
            (path / "codec.c").write_text(generate_codec(self.db), encoding="utf-8")
            subprocess.run(["cc", "-std=c99", "-shared", "-fPIC", "-Wall", "-Wextra",
                            "-Werror", str(path / "codec.c"), "-o", str(path / "codec.so")],
                           check=True)
            lib = ctypes.CDLL(str(path / "codec.so"))
            u8 = ctypes.c_uint8
            u64 = ctypes.c_uint64
            lib.archml_encode.argtypes = [ctypes.c_char_p, ctypes.POINTER(u64), ctypes.c_size_t,
                                          ctypes.POINTER(u8), ctypes.c_size_t,
                                          ctypes.POINTER(ctypes.c_size_t)]
            lib.archml_decode.argtypes = [ctypes.POINTER(u8), ctypes.c_size_t,
                                          ctypes.POINTER(ctypes.c_char_p), ctypes.POINTER(u64),
                                          ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
            for data, assembly in self.vectors:
                with self.subTest(assembly=assembly):
                    name, values = self.target.assemble(assembly)
                    ordered = [values[op["name"]] for inst in self.db["instructions"]
                               if inst["name"] == name for op in inst["operands"]]
                    inputs = (u64 * len(ordered))(*ordered)
                    out, size = (u8 * 24)(), ctypes.c_size_t()
                    self.assertEqual(lib.archml_encode(name.encode(), inputs, len(inputs), out,
                                                       len(out), ctypes.byref(size)), 0)
                    self.assertEqual(bytes(out[:size.value]), data)
                    decoded_name, decoded_size = ctypes.c_char_p(), ctypes.c_size_t()
                    decoded = (u64 * 5)()
                    self.assertEqual(lib.archml_decode(out, size.value, ctypes.byref(decoded_name),
                                                       decoded, len(decoded),
                                                       ctypes.byref(decoded_size)), 0)
                    self.assertEqual(decoded_name.value.decode(), name)
                    self.assertEqual(list(decoded[:decoded_size.value]), ordered)


if __name__ == "__main__":
    unittest.main()
