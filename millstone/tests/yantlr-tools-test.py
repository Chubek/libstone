#!/usr/bin/env python3
"""Tests orchestration with mock command-line tools, not Libstone backends."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
import sys
from contextlib import redirect_stderr
from io import StringIO

sys.dont_write_bytecode = True
path = Path(__file__).resolve().parents[1] / "library/yantlr/ly1-tools.py"
spec = importlib.util.spec_from_file_location("ly1_tools", path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class ToolTests(unittest.TestCase):
    def test_all_adapters(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            tool = root / "fake"
            tool.write_text("#!/usr/bin/env python3\nimport sys, pathlib, json\na=sys.argv[1:]\nif a[0] in ('execute','semantic'): print(json.dumps({'wide': 2**64-1}));sys.exit(0)\np=pathlib.Path(a[a.index('-o')+1])\nif '--target' in a and 'json' in a: p.write_text('{\"name\":\"test\"}')\nelif any(x.startswith('--mode=') for x in a): p.write_text('int x;')\nelse: p.write_bytes(b'\\x00\\xff')\n")
            tool.chmod(0o700)
            (root / "input").write_text("mock input")
            tasks = [dict(kind=k, key="sample", tool="fake", input="input") for k in module.SERVICES]
            for task in tasks:
                if task["kind"] == "assembler": task["target"] = "amd64"
            manifest = root / "manifest.json"
            manifest.write_text(json.dumps(tasks))
            out = root / "services.lua"
            self.assertEqual(module.main([str(manifest), str(out)]), 0)
            result = out.read_text()
            for service in module.SERVICES.values(): self.assertIn(service, result)
            self.assertIn("00ff", result)
            self.assertIn("18446744073709551615", result)
            with redirect_stderr(StringIO()): self.assertEqual(module.main([str(manifest), str(out)]), 1)

    def test_failure_does_not_publish(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            manifest = root / "manifest.json"
            manifest.write_text('[{"kind":"archml","key":"x","tool":"nonexistent","input":"none"}]')
            out = root / "services.lua"
            with redirect_stderr(StringIO()): self.assertEqual(module.main([str(manifest),str(out)]),1)
            self.assertFalse(out.exists())

if __name__ == "__main__": unittest.main()
