"""Tests for target/paradigm descriptions and catalog-wide validation."""
import copy
import json
import shutil
import tempfile
import sys
import pathlib
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))  # SDK dir
import am8sdk as a

D = a.default_targets_dir()   # resolves to cornerstone/Amalgam8/targets
FIX = pathlib.Path(__file__).resolve().parents[1] / "examples"


class TestTargets(unittest.TestCase):
    def test_list_targets(self):
        ids = a.list_targets(D)
        for expected in ("C", "C++", "Python", "Java", "SML", "OCaml", "Crystal", "Node", "JavaScript", "Tilly"):
            self.assertIn(expected, ids)
        self.assertEqual(len(ids), 10)

    def test_list_paradigms(self):
        ids = a.list_paradigms(D)
        for expected in ("imperative", "functional", "dataflow",
                         "category", "comblogic", "Kernel"):
            self.assertIn(expected, ids)
        self.assertEqual(len(ids), 6)

    def test_load_target_C_validates(self):
        t = a.load_target(D, "C")
        self.assertEqual(t.id, "C")
        self.assertEqual(a.validate_target(t.data, stem="C"), [])

    def test_load_paradigm_imperative_validates(self):
        p = a.load_paradigm(D, "imperative")
        self.assertEqual(p.id, "imperative")
        self.assertEqual(a.validate_paradigm(p.data, stem="imperative"), [])

    def test_validate_all_has_no_problems(self):
        # Key integration assertion: every .t/.ti is well formed and every
        # paradigm/hint cross-reference resolves to a real ti/*.ti file.
        result = a.validate_all(D, schema_path=a.default_schema_path(D))
        self.assertEqual(result["problems"], [],
                         "validate_all problems:\n  " + "\n  ".join(result["problems"]))
        self.assertIn("C", result["targets"])
        self.assertIn("imperative", result["paradigms"])

    def test_tilly_native_bridge_contract(self):
        target = a.load_target(D, "Tilly")
        kernel = a.load_paradigm(D, "Kernel")
        self.assertEqual(target.data["kind"], "native-bridge")
        self.assertEqual(target.data["semantic_profiles"], ["kernel-aot"])
        self.assertEqual(target.data["native_pipeline"]["source_standard"],
                         ["c89", "c99", "c11"])
        self.assertEqual(kernel.data["kernel_profile"]["specification"], "ISO/IEC 9899")
        self.assertEqual(target.data["native_pipeline"]["interface_format"],
                         kernel.data["kernel_profile"]["interface_format"])
        self.assertNotIn("declarations", target.data)
        amir = a.parse_am8("(library Demo (def value 42))")
        with self.assertRaisesRegex(a.AmirError, "not an AMIR renderer"):
            a.adapt(amir, target, kernel)

    def test_native_shape_rejects_renderer_fields_and_unknown_abi(self):
        good = a.load_target(D, "Tilly").data
        schema = json.loads(a.default_schema_path(D).read_text(encoding="utf-8"))
        self.assertEqual(a.validate_target(good, schema=schema, stem="Tilly"), [])
        mixed = dict(good, declarations={})
        self.assertTrue(a.validate_target(mixed, schema=schema, stem="Tilly"))
        bad = copy.deepcopy(good)
        bad["native_pipeline"]["interface_format"] = "guess-a-c-abi"
        self.assertTrue(a.validate_target(bad, stem="Tilly"))
        bad = copy.deepcopy(good)
        bad["native_pipeline"]["source_standard"] = ["c11", "c11", []]
        self.assertTrue(a.validate_target(bad, stem="Tilly"))

    def test_kernel_profile_must_agree_with_native_target(self):
        with tempfile.TemporaryDirectory() as temporary:
            custom = pathlib.Path(temporary) / "targets"
            shutil.copytree(D, custom)
            p = custom / "ti" / "Kernel.ti"
            kernel = json.loads(p.read_text(encoding="utf-8"))
            kernel["kernel_profile"]["c_standards"] = ["c11"]
            p.write_text(json.dumps(kernel), encoding="utf-8")
            problems = a.validate_all(custom)["problems"]
            self.assertTrue(any("native_pipeline.source_standard must match" in item
                                for item in problems), problems)

    def test_validate_target_rejects_broken_target(self):
        good = a.load_target(D, "C").data
        # missing a required section
        missing = copy.deepcopy(good)
        del missing["declarations"]
        self.assertTrue(a.validate_target(missing, stem="C"))
        # an unknown template placeholder
        bad_key = copy.deepcopy(good)
        bad_key["declarations"]["function"] = (
            "{prefix}{ret} {signature} {body}{not_a_key}")
        self.assertTrue(a.validate_target(bad_key, stem="C"))


if __name__ == "__main__":
    unittest.main()
