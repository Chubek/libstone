import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import typed_ir
import typus_smt as smt


class Backend:
    def __init__(self, status):
        self.status = status
        self.script = None

    def check(self, script):
        self.script = script
        return smt.Result(self.status)


class TypedIRTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.book = pathlib.Path(self.tmp.name) / "book.typ"
        self.book.write_text("module Demo\nsignature x : Int\n"
                             "signature b : Bool\nsignature implies : Bool -> Bool -> Bool\n"
                             "signature use : (sigma (y : Int) . Bool) -> Int\n"
                             "refine Nonnegative = Int where self >= 0\n"
                             "refine Step = Int where (self + 1 > self) and (self <= self + 2)\n"
                             "refine Logical = Bool where (self != self) or (self == self)\n"
                             "refine Opaque = Bool where implies(self,self)\n")

    def test_infer_and_serialize(self):
        result = typed_ir.build(self.book, "1 + 2")
        self.assertEqual(result["type"], "Int")
        self.assertEqual(result["evidence"]["kind"], "typus-kernel")
        self.assertEqual(json.loads(json.dumps(result))["version"], 1)
        self.assertEqual(result["nodes"], [{"id": "0", "type": "Int"},
                                           {"id": "0.1", "type": "Int"},
                                           {"id": "0.2", "type": "Int"}])

    def test_scoped_types_and_stable_occurrence_ids(self):
        expression = "lambda (A : Type, y : A, A : Type) => y"
        result = typed_ir.build(self.book, expression)
        annotations = result["nodes"]
        nodes = {node["id"]: node["type"] for node in annotations}
        self.assertEqual(nodes["0.3.2"], "Type")
        self.assertEqual(nodes["0.3.3.3"], "$local:0")
        self.assertNotIn("0.3.3.1", nodes)  # Binder name, not a term.
        self.assertEqual(annotations, typed_ir.build(self.book, expression)["nodes"])
        self.assertTrue(typed_ir.replay(self.book, json.loads(json.dumps(result))))

    def test_annotations_for_contextual_pair_and_lowered_arguments(self):
        result = typed_ir.build(self.book, "use(pair(1, True))")
        nodes = {node["id"]: node["type"] for node in result["nodes"]}
        self.assertEqual(nodes["0.0"][0], "pi")
        self.assertEqual(nodes["0.1"], ("sigma", "$bound:0", "Int", "Bool"))
        self.assertEqual(nodes["0.1.1"], "Int")
        self.assertEqual(nodes["0.1.2"], "Bool")
        self.assertNotIn("0.1.0", nodes)  # Pair marker, not a function head.
        result = typed_ir.build(ROOT / "examples/Peano.typ", "Add(1, 2)")
        nodes = {node["id"]: node["type"] for node in result["nodes"]}
        self.assertEqual(nodes["0.1.1"], "Nat")  # Lowered Zero
        self.assertEqual(nodes["0.2.1.1"], "Nat")

    def test_kernel_replay_rejects_tampering(self):
        result = typed_ir.build(self.book, "lambda y : Int => y", "(z : Int) -> Int")
        artifact = json.loads(json.dumps(result))
        self.assertTrue(typed_ir.replay(self.book, artifact))
        artifact["expression"][3] = "$bound:0"
        with self.assertRaisesRegex(ValueError, "does not match"):
            typed_ir.replay(self.book, artifact)
        artifact = json.loads(json.dumps(result))
        artifact["nodes"][-1]["type"] = "Bool"
        with self.assertRaisesRegex(ValueError, "does not match"):
            typed_ir.replay(self.book, artifact)

    def test_cli_output_replays(self):
        run = subprocess.run([sys.executable, str(ROOT / "typus"), "typed-ir",
                              str(self.book), "x", "--expected", "Int"],
                             check=True, capture_output=True, text=True)
        self.assertTrue(typed_ir.replay(self.book, json.loads(run.stdout)))

    def test_reject_invalid(self):
        with self.assertRaises(typed_ir._typus.Error):
            typed_ir.build(self.book, "True", "Int")
        with self.assertRaises(typed_ir._typus.Error):
            typed_ir.build(self.book, "x", "Nonnegative")

    def test_solver_proof_and_failure(self):
        solver = Backend(smt.Status.PROVED)
        result = typed_ir.build(self.book, "x", "Nonnegative", solver)
        self.assertEqual(result["evidence"]["trust"], "solver")
        self.assertNotIn("certificate", result["evidence"])
        with self.assertRaisesRegex(ValueError, "no replayable certificate"):
            typed_ir.replay(self.book, result)
        self.assertIn("(assert (not", solver.script)
        for status in (smt.Status.UNKNOWN, smt.Status.ERROR, smt.Status.COUNTEREXAMPLE):
            with self.subTest(status=status), self.assertRaises(ValueError):
                typed_ir.build(self.book, "x", "Nonnegative", Backend(status))

    def test_independent_affine_certificate(self):
        result = typed_ir.build(self.book, "x", "Step", Backend(smt.Status.PROVED))
        self.assertEqual(result["type"], "Step")
        self.assertEqual(result["nodes"], [{"id": "0", "type": "Int"}])
        artifact = json.loads(json.dumps(result))
        cert = artifact["evidence"]["certificate"]
        self.assertEqual(cert["kind"], "bool-affine-v1")
        self.assertEqual(cert["proof"]["premises"][0]["difference"], 1)
        self.assertTrue(typed_ir.replay(self.book, artifact))
        cert["proof"]["premises"][0]["difference"] = True
        with self.assertRaisesRegex(ValueError, "does not match"):
            typed_ir.replay(self.book, artifact)

        # A certificate against the old predicate cannot verify a changed
        # declaration, even if the statement, module, and node types match.
        self.book.write_text(self.book.read_text().replace("self + 1 > self", "self - 1 > self"))
        with self.assertRaisesRegex(ValueError, "instantiated predicate"):
            typed_ir.replay(self.book, result)

    def test_boolean_certificate_and_opaque_function(self):
        result = typed_ir.build(self.book, "b", "Logical", Backend(smt.Status.PROVED))
        proof = result["evidence"]["certificate"]["proof"]
        self.assertEqual(proof, {"rule": "or-right", "premises": [{"rule": "bool-equality-reflexive"}]})
        self.assertTrue(typed_ir.replay(self.book, result))
        solver = Backend(smt.Status.PROVED)
        with self.assertRaisesRegex(ValueError, "unsupported SMT expression"):
            typed_ir.build(self.book, "b", "Opaque", solver)
        self.assertIsNone(solver.script)


if __name__ == "__main__":
    unittest.main()
