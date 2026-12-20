import json
from pathlib import Path
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "sdk/examples"))
from typus_embed import Language, Session, Spec, Term, TypusError, request_json
from frontends import clike, mllike


class EmbeddingTests(unittest.TestCase):
    def test_inline_incremental_and_file_import(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "base.typ").write_text("module Base\nprimitive Token : Type\n")
            s = Session.from_source('module Inline\nimport "base.typ"\nsignature t : Token',
                                    filename="virtual.typ", base_dir=root)
            self.assertFalse((root / "virtual.typ").exists())
            self.assertEqual(s.infer("t"), "Token")
            s.load_file(root / "base.typ")  # already loaded
            s.load_source("def value : Int = 42")
            self.assertEqual(s.normalize("value"), "42")
            self.assertEqual(s.summary()["module"], "Inline")

    def test_transactional_inline_and_import_rollback(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "base.typ").write_text("primitive T : Type")
            s = Session.from_source("module Stable\ndef x : Int = 2")
            with self.assertRaisesRegex(TypusError, "bad.typ"):
                s.load_source('module Broken\nimport "base.typ"\ndef bad : Bool = 1',
                              filename="bad.typ", base_dir=root)
            self.assertEqual(s.summary()["module"], "Stable")
            self.assertEqual(s.normalize("x"), "2")
            with self.assertRaises(TypusError):
                s.infer("T")
            s.load_file(root / "base.typ")
            self.assertEqual(s.infer("T"), "Type")
            with self.assertRaises(TypusError):
                s.load_source("primitive Again : Type\nprimitive Again : Type")
            s.load_source("primitive Again : Type")

    def test_virtual_import_cycle(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "virtual.typ").write_text("primitive Wrong : Type")
            s = Session()
            with self.assertRaisesRegex(TypusError, "import cycle"):
                s.load_source('import "virtual.typ"', filename="virtual.typ", base_dir=root)
            self.assertEqual(s.summary()["declarations"], 0)

    def test_core_context_and_proof(self):
        p = Spec("Proof").theorem("id", "forall P : Prop. P -> P",
                                  "lambda P : Prop => lambda p : P => p").compile()
        self.assertTrue(p.verify("id", "forall P : Prop. P -> P"))
        self.assertEqual(p.infer(Term.binary("+", "x", Term.literal(2)),
                                 context={"x": "Int"}), "Int")
        self.assertEqual(p.infer("x", context={"A": "Type", "x": "A"}), "A")
        with self.assertRaises(TypusError):
            p.verify("True", "Int")
        self.assertEqual(p.infer("True"), "Bool")
        self.assertTrue(p.verify(Term.lambda_("x", "Int", "x"), Term.arrow("Int", "Int")))
        self.assertEqual(p.infer(Term.literal('a"),\nimport "x"')), "String")
        self.assertEqual(p.infer(Term.literal(1e-8)), "Float64")

    def test_type_rules_and_frontends(self):
        c = Language(Session.from_file(ROOT / "sdk/examples/Clike.typ"), clike)
        scope = Term.call("extend", "Empty", Term.literal("x"), "CInt")
        self.assertEqual(c.infer(("address", ("var", "x")), context=scope).type, "Ptr(CInt)")
        self.assertEqual(c.check(("int", 9), "CInt")["rule"], "IntegerType")
        with self.assertRaises(TypusError):
            c.check(("int", 9), "CBool")
        with self.assertRaises(TypusError):
            c.infer(("address", ("int", 9)), context=scope)
        self.assertEqual(c.session.derive(Term.call("Lvalue", scope, Term.call("Var", Term.literal("x")), "CInt"))["rule"],
                         "VariableLvalue")
        ml = Language(Session.from_file(ROOT / "sdk/examples/MLlike.typ"), mllike)
        ast = ("let", "id", ("lambda", "x", "TInt", ("var", "x")),
               ("apply", ("var", "id"), ("int", 42)))
        self.assertEqual(ml.infer(ast).type, "TInt")
        self.assertEqual(ml.infer(("pair", ("int", 2), ("int", 3))).type, "Product(TInt, TInt)")
        with self.assertRaises(TypusError):
            ml.infer(("apply", ("int", 1), ("int", 2)))

    def test_artifacts_native_generation_and_pts(self):
        s = Session.from_file(ROOT / "examples/Types.typ")
        artifact = s.typed_ir("1 + 1")
        self.assertTrue(s.replay_ir(artifact))
        artifact["type"] = "Bool"
        with self.assertRaises(ValueError):
            s.replay_ir(artifact)
        self.assertEqual(s.typemap("c")["abi"]["types"]["Int32"]["c"], "int32_t")
        stlc = Session.from_file(ROOT / "examples/STLC.typ")
        self.assertIn("Term infer", stlc.generate("c++"))
        self.assertIn("let infer", stlc.generate("ocaml"))
        cube = Session.from_file(ROOT / "examples/Cube.typ")
        self.assertEqual(cube.infer("forall A : Star. A -> A", theory="SystemF"), "Star")
        with self.assertRaises(TypusError):
            cube.infer("forall A : Star. A -> A", theory="LambdaArrow")

    def test_session_isolation_budget_and_concurrent_queries(self):
        s = Session.from_source("def result : Int = 1", fuel=100)
        t = Session.from_source("def result : Bool = True")
        self.assertEqual(t.infer("result"), "Bool")
        with ThreadPoolExecutor(max_workers=4) as pool:
            self.assertEqual(list(pool.map(lambda _: s.infer("result+1"), range(50))), ["Int"] * 50)
        s.clear()
        with self.assertRaises(TypusError):
            s.infer("result")
        self.assertEqual(t.infer("result"), "Bool")

    def test_builder_rules_and_types(self):
        spec = (Spec("Constructed")
                .variant("Ty", {"TInt": []})
                .variant("Expr", {"Integer": ["Int"]})
                .variant("Context", {"Empty": []})
                .judgment("HasType", {"G": "Context", "e": "Expr", "T": "Ty"})
                .rule("T_Integer", "HasType(G,Integer(n),TInt)",
                      given={"G": "Context", "n": "Int"})
                .variant("Option", {"None": [], "Some": ["A"]}, parameters={"A": "Type"})
                .record("Entry", {"key": "String", "value": "Int"})
                .refine("Positive", "Int", "self > 0"))
        session = spec.compile()
        self.assertEqual(session.infer_object("Integer(2)").type, "TInt")
        self.assertEqual(session.infer('MkEntry("key", 2)'), "Entry")
        self.assertTrue(session.verify("2", "Positive"))
        self.assertEqual(session.infer("Some(Int,2)"), "Option(Int)")

    def test_json_request(self):
        s = Session()
        def request(op, **args):
            return json.loads(request_json(s, json.dumps(dict(version=1, op=op, args=args))))
        self.assertEqual(request("infer", expression="1+2"), "Int")
        self.assertIs(request("verify", expression="1", expected="Int"), True)
        with self.assertRaises(TypusError):
            request("verify", expression="True", expected="Int")
        with self.assertRaises(ValueError):
            request_json(s, '{"version":2,"op":"infer"}')
        with self.assertRaises(ValueError):
            request("load_source", source="primitive Bad : Type")
        self.assertEqual(request("infer", expression="True"), "Bool")


if __name__ == "__main__":
    unittest.main()
