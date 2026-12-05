"""Tests for the template renderer / adapter engine."""
import shutil
import subprocess
import sys
import pathlib
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))  # SDK dir
import am8sdk as a

D = a.default_targets_dir()   # resolves to cornerstone/Amalgam8/targets
FIX = pathlib.Path(__file__).resolve().parents[1] / "examples"


class TestEngine(unittest.TestCase):
    def _minimal(self):
        return a.load_amir(FIX / "minimal.amir.json")

    def test_adapt_every_target(self):
        amir = self._minimal()
        for tid in a.list_targets(D):
            with self.subTest(target=tid):
                t = a.load_target(D, tid)
                p = a.load_paradigm(D, t.data["paradigm"])
                if t.data["kind"] == "native-bridge":
                    with self.assertRaisesRegex(a.AmirError, "not an AMIR renderer"):
                        a.adapt(amir, t, p)
                    continue
                out = a.adapt(amir, t, p)
                self.assertIsInstance(out, str)
                self.assertTrue(out.strip())

    @unittest.skipUnless(shutil.which("node"), "requires Node.js")
    def test_node_arithmetic_module(self):
        with tempfile.TemporaryDirectory() as td:
            out = pathlib.Path(td) / "arithmetic.mjs"
            a.adapt_file(str(FIX / "arithmetic.amir.json"), D, "Node", out_path=str(out))
            subprocess.run([
                "node", "--input-type=module", "-e",
                "import assert from 'node:assert/strict';"
                "import {Pair, square, accumulate} from './arithmetic.mjs';"
                "assert.equal(new Pair(3, 5).second, 5);"
                "assert.equal(square(7), 49);"
                "assert.equal(accumulate(4), 6);"
                "assert.equal(accumulate(5), 8);",
            ], cwd=td, check=True)

    def test_c_output_contains_expected_fragments(self):
        t = a.load_target(D, "C")
        p = a.load_paradigm(D, t.data["paradigm"])
        out = a.adapt(self._minimal(), t, p)
        self.assertIn("minimal_answer", out)
        self.assertIn("return", out)

    def test_renderer_adapt_equals_module_adapt(self):
        t = a.load_target(D, "C")
        p = a.load_paradigm(D, t.data["paradigm"])
        amir = self._minimal()
        self.assertEqual(a.Renderer(amir, t, p).adapt(), a.adapt(amir, t, p))

    def test_adapt_file_writes_a_file(self):
        with tempfile.TemporaryDirectory() as td:
            out = pathlib.Path(td) / "out.h"
            result = a.adapt_file(str(FIX / "minimal.amir.json"), D, "C",
                                  out_path=str(out))
            self.assertTrue(out.exists())
            text = out.read_text(encoding="utf-8")
            self.assertTrue(text.strip())
            self.assertEqual(result, text)

    def test_parse_am8_to_adapt(self):
        t = a.load_target(D, "C")
        p = a.load_paradigm(D, t.data["paradigm"])
        amir = a.parse_am8((FIX / "minimal.am8").read_text(encoding="utf-8"))
        out = a.adapt(amir, t, p)
        self.assertIsInstance(out, str)
        self.assertIn("minimal_answer", out)

    def test_arithmetic_amir_renders_every_target(self):
        amir = a.load_amir(FIX / "arithmetic.amir.json")
        for tid in a.list_targets(D):
            with self.subTest(target=tid):
                t = a.load_target(D, tid)
                p = a.load_paradigm(D, t.data["paradigm"])
                if t.data["kind"] == "native-bridge":
                    with self.assertRaisesRegex(a.AmirError, "not an AMIR renderer"):
                        a.adapt(amir, t, p)
                    continue
                out = a.adapt(amir, t, p)
                self.assertIsInstance(out, str)
                self.assertTrue(out.strip())


if __name__ == "__main__":
    unittest.main()
