#!/usr/bin/env python3
import argparse
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ChickenML"))
import chickenml as ml


class ChickenCollectionsTest(unittest.TestCase):
    source = (ROOT / "Stdlib/ChickenCollections.sml").read_bytes()

    def run_ml(self, expression):
        source = self.source + b"\nval main = " + expression.encode("utf-8")
        return ml.run(source, self.parser)[0]

    def check_cases(self, cases):
        for name, expression in cases:
            with self.subTest(case=name):
                self.assertIs(self.run_ml(expression), True)

    def test_option(self):
        self.check_cases((
            ("map is polymorphic", """
                (optionMap Int.toString (Some 12), optionMap not (Some true))
                    = (Some "12", Some false)
            """),
            ("map skips None", "optionMap (fn x => x div 0) None = None"),
            ("bind Some", "optionBind (fn n => Some (n + 1)) (Some 4) = Some 5"),
            ("bind can return None", "optionBind (fn _ => None) (Some 4) = None"),
            ("bind skips None", "optionBind (fn x => Some (x div 0)) None = None"),
            ("default", '(optionGetOrElse "a" (Some "b"), optionGetOrElse 2 None) = ("b", 2)'),
        ))

    def test_result(self):
        self.check_cases((
            ("map success", 'resultMap Int.toString (Ok 3) = Ok "3"'),
            ("map preserves error", 'resultMap (fn x => x div 0) (Err "bad") = Err "bad"'),
            ("mapError on error", 'resultMapError Int.toString (Err 2) = Err "2"'),
            ("mapError preserves success", "resultMapError (fn x => x div 0) (Ok true) = Ok true"),
            ("bind success", "resultBind (fn n => Ok (n + 1)) (Ok 2) = Ok 3"),
            ("bind can fail", "resultBind (fn _ => Err false) (Ok 2) = Err false"),
            ("bind preserves error", "resultBind (fn x => Ok (x div 0)) (Err true) = Err true"),
        ))

    def test_list_operations(self):
        self.check_cases((
            ("findMap stops at first Some", """
                findMap (fn n => if n = 0 then None else Some (Int.toString (8 div n)))
                    [0, 2, 4] = Some "4"
                andalso
                findMap (fn n => if n = 2 then Some true else Some (1 div n = 0))
                    [2, 0] = Some true
            """),
            ("findMap without a match", "findMap (fn _ => None) [1, 2] = None"),
            ("filterMap keeps order and repeats", """
                filterMap (fn n => if n mod 2 = 0 then Some (Int.toString n) else None)
                    [4, 1, 2, 3, 4] = ["4", "2", "4"]
            """),
            ("stable partition", "partition (fn n => n > 2) [3, 1, 5, 0, 3] = ([3, 5, 3], [1, 0])"),
            ("traverseResult keeps order", """
                traverseResult (fn n => Ok (Int.toString n)) [4, 1, 2] = Ok ["4", "1", "2"]
            """),
            ("traverseResult stops at first error", """
                traverseResult
                    (fn n => if n < 0 then Err (Int.toString n) else Ok (8 div n))
                    [2, ~1, ~2, 0] = Err "~1"
            """),
            ("empty lists", """
                (findMap Some [], filterMap Some [], partition not [], traverseResult Ok [])
                    = (None, [], ([], []), Ok [])
            """),
        ))

    def test_association_lists_and_deduplication(self):
        self.check_cases((
            ("first binding wins and missing is None", """
                let val entries = [("a", 1), ("b", 2), ("a", 3)]
                in (assocLookup "a" entries, assocLookup "c" entries) = (Some 1, None) end
            """),
            ("only the key needs equality", """
                case assocLookup "negate" [("negate", not)] of
                    Some predicate => predicate false
                  | None => false
            """),
            ("put replaces first occurrence and removes later duplicates", """
                assocPut "b" 9 [("a", 1), ("b", 2), ("c", 3), ("b", 4), ("a", 5)]
                    = [("a", 1), ("b", 9), ("c", 3), ("a", 5)]
            """),
            ("put appends an absent key with a different value type", """
                assocPut 3 true [(1, false), (2, true)] = [(1, false), (2, true), (3, true)]
            """),
            ("remove all occurrences while leaving other entries", """
                let val entries = [("b", 1), ("a", 2), ("b", 3), ("a", 4)]
                in assocRemove "b" entries = [("a", 2), ("a", 4)]
                   andalso assocRemove "c" entries = entries end
            """),
            ("empty association list", """
                (assocLookup true [], assocRemove false [], assocPut "a" () [])
                    = (None, [], [("a", ())])
            """),
            ("deduplicate by a structural key, retaining first payloads", """
                stableDistinctBy (fn (key, _) => key)
                    [((true, [2]), "a"), ((false, []), "b"), ((true, [2]), "c"),
                     ((true, [1]), "d"), ((false, []), "e")]
                    = [((true, [2]), "a"), ((false, []), "b"), ((true, [1]), "d")]
            """),
            ("empty deduplication", "stableDistinctBy (fn x => x) [] = []"),
        ))

    def test_type_errors(self):
        for expression, message in (
            ("resultMap not (Some true)", "ML type mismatch"),
            ("assocLookup (fn x => x) []", "equality"),
            ("assocRemove (fn x => x) []", "equality"),
            ("assocPut (fn x => x) 0 []", "equality"),
            ("stableDistinctBy (fn _ => fn x => x) [1]", "equality"),
        ):
            with self.subTest(expression=expression), self.assertRaisesRegex(ml.Error, message):
                self.run_ml(expression)

    def test_collection_calls_respect_depth_limit(self):
        with self.assertRaisesRegex(ml.Error, "ChickenML resource limit"):
            self.run_ml("""
                let
                    fun double xs = xs @ xs
                    val eight = [1, 2, 3, 4, 5, 6, 7, 8]
                in
                    findMap (fn _ => None) (double (double (double (double eight))))
                end
            """)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description="Test ChickenCollections through the Shiba30 SML parser.")
    cli.add_argument("--parser", type=Path, required=True)
    ChickenCollectionsTest.parser = cli.parse_args().parser.resolve()
    unittest.main(argv=[sys.argv[0]])
