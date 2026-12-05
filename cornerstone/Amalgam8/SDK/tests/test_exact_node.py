"""Semantic acceptance tests, including execution by the real Node runtime."""

import json
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

from am8sdk import Target, adapt, default_targets_dir, load_target
from am8sdk.amir import AmirError, empty_amir, validate_amir
from am8sdk.exact import lower_exact_int
from am8sdk.miniml import parse_miniml

SDK = pathlib.Path(__file__).resolve().parents[1]


class TestExactNode(unittest.TestCase):
    def setUp(self):
        self.target = load_target(default_targets_dir(), "Node")

    def lower(self, source):
        return lower_exact_int(parse_miniml(source), self.target)

    def test_explicit_alias_erasure_and_typed_binding_order(self):
        unit = self.lower("type amount = int;; let n : amount = 007;; let result = +n;;")
        self.assertEqual(["n", "result"], [d["name"] for d in unit["declarations"]])
        self.assertIn("export const n = 7n;", adapt(unit, self.target))
        self.assertIn("export const result = n;", adapt(unit, self.target))

    def test_fail_instead_of_rendering_c_or_untyped_unsupported_constructs(self):
        for source, diagnostic in (
            ("let quotient = true / 3", "expected int, got bool"),
            ("let y = x;; let x = 1", "unbound value"),
            ("let flag = true;; let flag = false", "duplicate value"),
            ("let answer : bool = 1", "expected bool"),
            ("let class = 1", "reserved by the Node target"),
            ("type t = float;; let x = 3", "unsupported type"),
            ("let rec f x = x", "expected a lowercase identifier"),
            ("(* outer (* nested *)", "unterminated comment"),
        ):
            with self.subTest(source=source):
                with self.assertRaisesRegex(AmirError, diagnostic):
                    self.lower(source)
        unit = empty_amir()
        unit["declarations"] = [dict(kind="raw_c", name="", raw="/* source */")]
        self.assertEqual([], validate_amir(unit))
        with self.assertRaisesRegex(AmirError, r"unsupported declaration 'raw_c'"):
            lower_exact_int(unit, self.target)
        unit["mode"], unit["entry"], unit["entry_raw"] = "cli", "exit(0)", True
        with self.assertRaisesRegex(AmirError, "API modules only"):
            lower_exact_int(unit, self.target)

    def test_reject_other_targets(self):
        with self.assertRaisesRegex(AmirError, "requires the Node target"):
            lower_exact_int(parse_miniml("let n = 1"),
                            load_target(default_targets_dir(), "Python"))

    def test_exact_int_marker_and_node_capability(self):
        unit = parse_miniml("let n = 1")
        self.assertEqual(unit["source_semantics"], "exact-int")
        lower_exact_int(unit, self.target)
        unit["source_semantics"] = "am8-c"
        with self.assertRaisesRegex(AmirError, "source semantics 'am8-c'"):
            lower_exact_int(unit, self.target)
        target = Target(dict(self.target.data, semantic_profiles=[]), self.target.path)
        with self.assertRaisesRegex(AmirError, "declaring exact-int"):
            lower_exact_int(empty_amir(), target)

    def test_type_error_has_operator_location(self):
        unit = parse_miniml("let n = 2\nlet bad = n / true", "input.ml")
        with self.assertRaisesRegex(AmirError, r"input\.ml:2:13 .*expected int, got bool"):
            lower_exact_int(unit, self.target)

    @unittest.skipUnless(shutil.which("node"), "Node is required for runtime validation")
    def test_miniml_cli_and_value_semantics_in_node(self):
        with tempfile.TemporaryDirectory() as td:
            td = pathlib.Path(td)
            src, js, harness = (td / p for p in ("example.ml", "example.mjs", "verify.mjs"))
            src.write_text("""
                (* Comments may nest: (* inner *) *)
                let quotient = (-7) / 3;;
                let remainder = (-7) mod 3
                let scaled = 9007199254740993 + 2
                let guarded = false && (1 / 0 = 0)
                let ok = not guarded && (quotient = -2)
            """, encoding="utf-8")
            subprocess.run([sys.executable, "-m", "am8sdk", "adapt", "-t", "Node",
                            "--from-ml", str(src), "-o", str(js)],
                           cwd=SDK, check=True, capture_output=True, timeout=15)
            harness.write_text("""
                import assert from 'node:assert/strict';
                import { quotient, remainder, scaled, guarded, ok } from './example.mjs';
                assert.equal(quotient, -2n);
                assert.equal(remainder, -1n);
                assert.equal(scaled, 9007199254740995n);
                assert.equal(guarded, false);
                assert.equal(ok, true);
            """, encoding="utf-8")
            subprocess.run(["node", str(harness)], check=True, capture_output=True, timeout=15)
            # Round-trip through the versioned AMIR interface and use the explicit mode.
            amir = td / "example.amir.json"
            amir.write_text(json.dumps(parse_miniml(src.read_text(encoding="utf-8"))),
                            encoding="utf-8")
            before = js.read_bytes()
            subprocess.run([sys.executable, "-m", "am8sdk", "adapt", "-t", "Node",
                            "--semantics", "exact-int", str(amir), "-o", str(js)],
                           cwd=SDK, check=True, capture_output=True, timeout=15)
            self.assertEqual(before, js.read_bytes())
            src.write_text("let bad = 1 / 0", encoding="utf-8")
            subprocess.run([sys.executable, "-m", "am8sdk", "adapt", "-t", "Node",
                            "--from-ml", str(src), "-o", str(js)],
                           cwd=SDK, check=True, capture_output=True, timeout=15)
            proc = subprocess.run(["node", str(js)], capture_output=True, text=True, timeout=15)
            self.assertNotEqual(0, proc.returncode)
            self.assertIn("RangeError", proc.stderr)
