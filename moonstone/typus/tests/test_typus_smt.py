import os
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from typus_smt import (Sort, Expr, var, lit, app, obligation_script, verify,
                       Status, Result, CommandBackend, HeadstoneBackend, verify_typus_refinement)


def load_typus(root):
    loader = SourceFileLoader("typus_smt_test_kernel", str(root / "typus"))
    module = module_from_spec(spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    return module


class SMTTests(unittest.TestCase):
    def test_encoding_and_validation(self):
        x = var("self) (assert false", Sort.INT)
        script = obligation_script([app("<=", lit(-2), x)], app("=", x, lit(3)))
        self.assertNotIn("self)", script)
        self.assertIn("(assert (<= (- 2) v0))", script)
        with self.assertRaises(ValueError):
            app("+", x, lit(True))
        with self.assertRaises(ValueError):
            obligation_script([], Expr(Sort.BOOL, "lit", (3,)))
        with self.assertRaises(ValueError):
            obligation_script([var("x", Sort.INT)], lit(True))
        with self.assertRaises(ValueError):
            obligation_script([var("x", Sort.BOOL)], app("=", var("x", Sort.INT), lit(0)))

    def test_command_responses(self):
        goal = lit(True)
        def backend(output, exit_code=0):
            return CommandBackend([sys.executable, "-c",
                                   "import sys; sys.stdin.read(); print(%r); sys.exit(%d)" %
                                   (output, exit_code)])
        for output, status in [("unsat", Status.PROVED), ("sat", Status.COUNTEREXAMPLE),
                               ("unknown", Status.UNKNOWN), ("unsat\nsat", Status.ERROR),
                               ("(error bad)", Status.ERROR), ("", Status.ERROR)]:
            with self.subTest(output=output):
                self.assertEqual(verify([], goal, backend(output)).status, status)
        self.assertEqual(verify([], goal, backend("unsat", 1)).status, Status.ERROR)
        self.assertEqual(verify([], goal, CommandBackend(["/no/such/solver"])).status, Status.ERROR)
        slow = CommandBackend([sys.executable, "-c", "import time; time.sleep(2)"], timeout=0.01)
        self.assertEqual(verify([], goal, slow).status, Status.ERROR)

    def test_typus_adapter_validation(self):
        root = Path(__file__).resolve().parents[1]
        typus = load_typus(root)
        kernel = typus.Kernel()
        kernel.load(root / "examples/Types.typ")
        class Capture:
            scripts = []
            def check(self, script):
                self.scripts.append(script)
                return Result(Status.PROVED)
        backend = Capture()
        self.assertEqual(verify_typus_refinement(
            typus, kernel, "x", "Month", {"x": "Int"}, backend,
            ["x == 5"]).status, Status.PROVED)
        self.assertEqual(len(backend.scripts), 2)
        self.assertIn("(assert (= v0 5))", backend.scripts[0])
        self.assertIn("(not (<= 1 v0))", backend.scripts[0])
        self.assertIn("(not (<= v0 12))", backend.scripts[1])
        with self.assertRaises(ValueError):
            verify_typus_refinement(typus, kernel, "x", "Month", {"x": "Float64"}, backend)
        with self.assertRaises(typus.Error):
            verify_typus_refinement(typus, kernel, "True", "Month", {}, backend)
        with self.assertRaises(ValueError):
            verify_typus_refinement(typus, kernel, "x * 2", "Month", {"x": "Int"}, backend)
        with self.assertRaises(ValueError):
            verify_typus_refinement(typus, kernel, "1", "Int", {}, backend)

    @unittest.skipUnless(os.environ.get("SMTLIB2_C_LIB"), "set SMTLIB2_C_LIB to exercise Headstone")
    def test_headstone(self):
        backend = HeadstoneBackend(os.environ["SMTLIB2_C_LIB"])
        p = var("p", Sort.BOOL)
        self.assertEqual(verify([p], p, backend).status, Status.PROVED)
        self.assertEqual(verify([], p, backend).status, Status.COUNTEREXAMPLE)
        x = var("x", Sort.INT)
        result = verify([app(">=", x, lit(1)), app("<=", x, lit(2))],
                        app(">", x, lit(0)), backend)
        self.assertEqual(result.status, Status.PROVED, result.detail)
        root = Path(__file__).resolve().parents[1]
        typus = load_typus(root)
        kernel = typus.Kernel()
        kernel.load(root / "examples/Types.typ")
        result = verify_typus_refinement(typus, kernel, "x", "Month", {"x": "Int"},
                                         backend, ["x >= 1", "x <= 12"])
        self.assertEqual(result.status, Status.PROVED, result.detail)
        result = verify_typus_refinement(typus, kernel, "13", "Month", {}, backend)
        self.assertEqual(result.status, Status.COUNTEREXAMPLE, result.detail)


if __name__ == "__main__":
    unittest.main()
