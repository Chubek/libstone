"""Exercise the actual external LLVM-IR-to-PTX integration."""

from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
EXPECTED = (
    "ld.param.b32",
    "ld.param.b64",
    "add.s32",
    "sub.s32",
    "mul.lo.s32",
    "shl.b32",
    "xor.b32",
    "setp.lt.u32",
    "selp.b32",
    "st.global.b32",
    "ret",
)


class NVPTXIntegrationTests(unittest.TestCase):
    def test_text_fixture_records_expected_operations(self):
        source = (HERE / "integer-baseline.ptx").read_text()
        for mnemonic in EXPECTED:
            with self.subTest(mnemonic=mnemonic):
                self.assertRegex(source, rf"(?m)^\s*{re.escape(mnemonic)}(?:\s|;)")

    @unittest.skipUnless(shutil.which("llc"), "LLVM llc is not installed")
    def test_target_compile_emits_real_ptx(self):
        with tempfile.TemporaryDirectory(prefix="archml-nvptx-") as temp:
            output = Path(temp) / "kernel.ptx"
            subprocess.run(
                [
                    sys.executable, "-m", "archml", "target-compile", "nvptx",
                    str(HERE / "integer-baseline.ll"), "-o", str(output),
                ],
                cwd=ROOT, check=True, capture_output=True, text=True,
            )
            text = output.read_text()
        self.assertRegex(text, r"(?m)^\s*\.version\s+6\.3\b")
        self.assertRegex(text, r"(?m)^\s*\.target\s+sm_75\b")
        self.assertRegex(text, r"(?m)^\s*\.address_size\s+64\b")
        self.assertRegex(text, r"(?m)^\s*\.visible\s+\.entry\s+integer_baseline\b")
        for mnemonic in EXPECTED:
            with self.subTest(mnemonic=mnemonic):
                self.assertRegex(text, rf"(?m)^\s*{re.escape(mnemonic)}(?:\s|;)")


if __name__ == "__main__":
    unittest.main()
