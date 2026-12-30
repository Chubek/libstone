"""Exercise source targets through the CLI and the real external toolchains."""

from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from archml.diagnostics import ArchMLError
from archml.target_compile import compile_target


ROOT = Path(__file__).resolve().parents[1]
SPECS = ROOT / "stdspec"


class TargetCompileTests(unittest.TestCase):
    def cli(self, *args):
        return subprocess.run(
            [sys.executable, "-B", "-m", "archml", "target-compile", *args],
            cwd=ROOT, capture_output=True, check=False,
        )

    def require_tool(self, name, flag="--version", capability=None):
        tool = shutil.which(name)
        if tool is None:
            self.skipTest(f"{name} is unavailable")
        if capability is not None:
            result = subprocess.run([tool, flag], capture_output=True, text=True, check=False)
            if capability not in result.stdout:
                self.skipTest(f"{name} lacks {capability}")

    def assert_success(self, result):
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors="replace"))

    def test_nvptx_emits_text_with_the_expected_profile_and_operations(self):
        self.require_tool("llc", capability="nvptx64")
        source = SPECS / "nvptx/integer-baseline.ll"
        result = self.cli("nvptx", source, "-o", "-")
        self.assert_success(result)
        ptx = result.stdout.decode("ascii")
        for directive in (".version 6.3", ".target sm_75", ".address_size 64",
                          ".visible .entry integer_baseline("):
            self.assertIn(directive, ptx)
        # LLVM may renumber registers or choose different signedness spellings.
        opcodes = re.findall(r"^\s+([a-z]+)(?:\.[\w.]+)?[ \t]", ptx, re.MULTILINE)
        for operation in ("ld", "add", "sub", "mul", "shl", "xor", "setp", "selp", "st"):
            self.assertIn(operation, opcodes)

    def test_sycl_emits_a_valid_opencl_spirv_module(self):
        self.require_tool("clang++", "--help", "-fsycl-device-only")
        self.require_tool("llc", capability="spirv64")
        self.require_tool("spirv-val")
        source = SPECS / "sycl/store.cpp"
        with TemporaryDirectory() as directory:
            output = Path(directory) / "store.spv"
            self.assert_success(self.cli("sycl", source, "-o", output))
            self.assertEqual(output.read_bytes()[:8], bytes.fromhex("0302230700020100"))
            self.assert_success(subprocess.run(
                ["spirv-val", "--target-env", "opencl2.2", output],
                capture_output=True, check=False,
            ))

    def test_directx_emits_a_dxil_container(self):
        self.require_tool("dxc")
        result = self.cli("directx", SPECS / "directx/compute-ids.hlsl", "-o", "-")
        self.assert_success(result)
        self.assertTrue(result.stdout.startswith(b"DXBC"))
        self.assertIn(b"DXIL", result.stdout)

    def test_failure_leaves_existing_output_alone(self):
        with TemporaryDirectory() as directory:
            work = Path(directory)
            output = work / "existing.ptx"
            output.write_bytes(b"existing output")
            result = self.cli("nvptx", SPECS / "nvptx/integer-baseline.ll",
                              "--compiler", work / "missing-llc", "-o", output)
            self.assertEqual(result.returncode, 1)
            self.assertIn(b"nvptx: cannot run", result.stderr)
            self.assertEqual(output.read_bytes(), b"existing output")

    def test_sycl_checks_each_producer_before_invoking_its_consumer(self):
        source = SPECS / "sycl/store.cpp"
        with patch("archml.target_compile._run") as run:
            with self.assertRaisesRegex(ArchMLError, "'clang[+][+]' produced no output"):
                compile_target("sycl", source)
            self.assertEqual(run.call_count, 1)

        def fake_run(target, compiler, *args):
            output = args[args.index("-o") + 1]
            output.write_bytes(b"bitcode" if compiler == "clang++" else b"")

        with patch("archml.target_compile._run", side_effect=fake_run) as run:
            with self.assertRaisesRegex(ArchMLError, "'llc' produced no output"):
                compile_target("sycl", source)
            self.assertEqual(run.call_count, 2)


if __name__ == "__main__":
    unittest.main()
