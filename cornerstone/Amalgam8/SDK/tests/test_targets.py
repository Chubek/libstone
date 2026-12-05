"""Tests for target/paradigm descriptions and catalog-wide validation."""
import copy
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
        for expected in ("C", "C++", "Python", "Java", "SML", "OCaml", "Crystal", "Node"):
            self.assertIn(expected, ids)
        self.assertEqual(len(ids), 8)

    def test_list_paradigms(self):
        ids = a.list_paradigms(D)
        for expected in ("imperative", "functional", "dataflow",
                         "category", "comblogic"):
            self.assertIn(expected, ids)
        self.assertEqual(len(ids), 5)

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
