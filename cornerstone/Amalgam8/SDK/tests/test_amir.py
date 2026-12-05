"""Tests for AMIR loading, structural validation and the .am8 front-end."""
import json
import sys
import pathlib
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))  # SDK dir
import am8sdk as a

D = a.default_targets_dir()   # resolves to cornerstone/Amalgam8/targets
FIX = pathlib.Path(__file__).resolve().parents[1] / "examples"


class TestAmir(unittest.TestCase):
    def test_load_minimal_roundtrips(self):
        d = a.load_amir(FIX / "minimal.amir.json")
        self.assertIsInstance(d, dict)
        self.assertEqual(a.validate_amir(d), [])
        # round-trip through JSON text and through the dict fast-path
        self.assertEqual(a.load_amir(json.dumps(d)), d)
        self.assertEqual(a.load_amir(d), d)

    def test_load_arithmetic_roundtrips(self):
        d = a.load_amir(FIX / "arithmetic.amir.json")
        self.assertIsInstance(d, dict)
        self.assertEqual(a.validate_amir(d), [])
        self.assertEqual(a.load_amir(json.dumps(d)), d)
        self.assertEqual(a.load_amir(d), d)

    def test_validate_amir_valid(self):
        self.assertEqual(a.validate_amir(a.load_amir(FIX / "minimal.amir.json")), [])
        self.assertEqual(a.validate_amir(a.load_amir(FIX / "arithmetic.amir.json")), [])
        self.assertEqual(a.validate_amir(a.empty_amir()), [])

    def test_validate_amir_rejects_malformed(self):
        good = a.load_amir(FIX / "minimal.amir.json")
        # bad version
        self.assertTrue(a.validate_amir(dict(good, amir="9.9")))
        # missing name
        self.assertTrue(a.validate_amir(dict(good, name="")))
        # bad mode
        self.assertTrue(a.validate_amir(dict(good, mode="bogus")))
        # declarations not a list
        self.assertTrue(a.validate_amir(dict(good, declarations={})))
        # bad kind on a declaration
        bad_kind = json.loads(json.dumps(good))
        bad_kind["declarations"][0]["kind"] = "not_a_kind"
        self.assertTrue(a.validate_amir(bad_kind))

    def test_empty_amir_valid(self):
        e = a.empty_amir("demo")
        self.assertEqual(a.validate_amir(e), [])
        self.assertEqual(e["amir"], "1.0")
        self.assertEqual(e["name"], "demo")

    def test_amir_error_raised_on_bad_amir(self):
        with self.assertRaises(a.AmirError):
            a.load_amir({"amir": "9.9", "name": "x", "mode": "api", "declarations": []})
        with self.assertRaises(a.AmirError):
            a.load_amir(json.dumps({"amir": "1.0", "name": "",
                                    "mode": "api", "declarations": []}))

    def test_parse_minimal_am8(self):
        amir = a.parse_am8((FIX / "minimal.am8").read_text(encoding="utf-8"))
        self.assertEqual(a.validate_amir(amir), [])
        decls = amir["declarations"]
        self.assertEqual(len(decls), 1)
        self.assertEqual(decls[0]["kind"], "function")
        self.assertEqual(decls[0]["name"], "minimal_answer")

    def test_parse_arithmetic_am8_decl_kinds(self):
        amir = a.parse_am8((FIX / "arithmetic.am8").read_text(encoding="utf-8"))
        self.assertEqual(a.validate_amir(amir), [])
        kinds = [d["kind"] for d in amir["declarations"]]
        self.assertEqual(kinds, ["alias", "constant", "record",
                                 "function", "function", "function"])

    def test_arithmetic_fixtures_are_equivalent(self):
        from_amir = a.load_amir(FIX / "arithmetic.amir.json")
        from_am8 = a.parse_am8((FIX / "arithmetic.am8").read_text(encoding="utf-8"))
        self.assertEqual(from_amir["name"], from_am8["name"])
        self.assertEqual([d["kind"] for d in from_amir["declarations"]],
                         [d["kind"] for d in from_am8["declarations"]])
        self.assertEqual([d["name"] for d in from_amir["declarations"]],
                         [d["name"] for d in from_am8["declarations"]])


if __name__ == "__main__":
    unittest.main()
