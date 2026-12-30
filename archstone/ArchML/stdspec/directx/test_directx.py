"""DXIL operation metadata, with optional real DirectX compiler check."""

import os
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory
import unittest

from archml.target_compile import compile_target


HERE = Path(__file__).resolve().parent


class DXILMetadataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = [
            line.split("\t")
            for line in (HERE / "op-id-golden.tsv").read_text().splitlines()
            if line and not line.startswith("#")
        ]

    def test_metadata_fixture_matches_ir(self):
        self.assertEqual(len(self.rows), 4)
        ir = (HERE / "compute-ids.ll").read_text()
        for name, number, callee, _, result, operands, _ in self.rows:
            with self.subTest(operation=name):
                suffix = r", i32 [0-2]" if operands == "i32 component" else ""
                self.assertRegex(
                    ir, rf"call {result} @{re.escape(callee)}"
                        rf"\(i32 {number}{suffix}\)"
                )

    @unittest.skipUnless(shutil.which(os.environ.get("DXC", "dxc")), "requires dxc")
    def test_real_compute_container(self):
        compiler = os.environ.get("DXC", "dxc")
        blob = compile_target("directx", HERE / "compute-ids.hlsl", compiler=compiler)
        self.assertTrue(blob.startswith(b"DXBC"))
        with TemporaryDirectory(prefix="archml-dxil-test-") as directory:
            path = Path(directory) / "shader.dxil"
            path.write_bytes(blob)
            dump = subprocess.check_output([compiler, "-dumpbin", str(path)], text=True)
        self.assertIn("NumThreads=(2,2,2)", dump)
        for _, number, callee, _, result, operands, _ in self.rows:
            suffix = r", i32 [0-2]" if operands == "i32 component" else ""
            self.assertRegex(
                dump, rf"call {result} @{re.escape(callee)}"
                      rf"\(i32 {number}{suffix}\)"
            )


if __name__ == "__main__":
    unittest.main()
