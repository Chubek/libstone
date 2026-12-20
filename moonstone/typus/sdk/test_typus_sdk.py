import json
from pathlib import Path
import sys
import tempfile
import unittest

from typus_sdk import Typus, TypusError


ROOT = Path(__file__).resolve().parents[1]


class ClientTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.script = Path(self.tmp.name) / "fake_cli.py"
        self.script.write_text(
            "import json, sys, time\n"
            "args = sys.argv[1:]\n"
            "if args[0] == 'fail':\n"
            " print('partial'); print('bad book', file=sys.stderr); sys.exit(7)\n"
            "if args[0] == 'sleep': time.sleep(2)\n"
            "if args[0] == 'derive': print('{not json'); sys.exit(0)\n"
            "print(json.dumps(args))\n",
            encoding="utf-8",
        )
        self.client = Typus([sys.executable, self.script], timeout=1)

    def test_arguments_and_options(self):
        result = self.client.infer("book with spaces.typ", 'Var("x")',
                                   context='extend(Empty,"x",TBool)',
                                   theory="SystemF", core=True, depth=3)
        self.assertEqual(json.loads(result), ["infer", "book with spaces.typ", 'Var("x")',
                         "--context", 'extend(Empty,"x",TBool)', "--theory", "SystemF",
                         "--core", "--depth", "3"])
        self.assertEqual(self.client.emit(Path("book.typ")), ["emit", "book.typ"])
        self.assertTrue(self.client.run("check", "book.typ").endswith("\n"))
        self.assertEqual(json.loads(self.client.normalize("b", "x", theory="T")),
                         ["normalize", "b", "x", "--theory", "T"])
        self.assertEqual(json.loads(self.client.verify("b", "x", "A", theory="T")),
                         ["verify", "b", "x", "A", "--theory", "T"])

    def test_errors(self):
        with self.assertRaises(TypusError) as caught:
            self.client.run("fail")
        self.assertEqual(caught.exception.returncode, 7)
        self.assertIn("bad book", caught.exception.stderr)
        self.assertIn("partial", caught.exception.stdout)
        with self.assertRaisesRegex(TypusError, "invalid JSON"):
            self.client.derive("book", "judgment")
        with self.assertRaisesRegex(TypusError, "timed out"):
            Typus([sys.executable, self.script], timeout=0.01).run("sleep")
        with self.assertRaisesRegex(TypusError, "Could not start"):
            Typus([str(Path(self.tmp.name) / "missing")]).check("book")

    def test_invalid_configuration(self):
        with self.assertRaises(TypeError):
            Typus("typus")
        with self.assertRaises(ValueError):
            Typus([])
        with self.assertRaises(ValueError):
            Typus(["typus"], timeout=0)


@unittest.skipUnless((ROOT / "typus").is_file(), "Typus executable is absent")
class IntegrationTests(unittest.TestCase):
    def test_peano_and_derivation(self):
        client = Typus()
        self.assertIn("OK", client.check(ROOT / "examples/Peano.typ"))
        self.assertEqual(client.normalize(ROOT / "examples/Peano.typ", "Add(2,3)"), "5")
        tree = client.derive(ROOT / "examples/STLC.typ", "Plus(Integer(1),Integer(2))")
        self.assertIsInstance(tree, dict)
        context = 'extend(Empty,"x",TBool)'
        self.assertEqual(client.infer(ROOT / "examples/STLC.typ", 'Var("x")',
                                      context=context), "TBool")
        self.assertIsInstance(client.derive(ROOT / "examples/STLC.typ", 'Var("x")',
                                            context=context, depth=64), dict)
        self.assertEqual(client.infer(ROOT / "examples/Cube.typ",
                                      "forall A : Star. A -> A", theory="SystemF"), "Star")
        self.assertTrue(client.subtype(ROOT / "examples/Types.typ",
                                       "Producer(UInt8)", "Producer(UInt16)"))
        self.assertEqual(client.emit(ROOT / "examples/STLC.typ")["module"], "STLC")
        self.assertEqual(client.typemap(ROOT / "examples/Peano.typ")["module"], "Peano")
        book = ROOT / "examples/Peano.typ"
        self.assertEqual(client.typemap(book, target="python")["abi"]["types"]["Bool"]["native"], "bool")
        ir = client.typed_ir(book, "Add(2,3)")
        self.assertEqual(ir["type"], "Nat")
        self.assertEqual(ir["evidence"]["kind"], "typus-kernel")
        with tempfile.TemporaryDirectory() as directory:
            artifact = Path(directory) / "typed-ir.json"
            artifact.write_text(json.dumps(ir), encoding="utf-8")
            self.assertTrue(client.replay_ir(book, artifact))
            ir["nodes"][0]["type"] = "Int"
            artifact.write_text(json.dumps(ir), encoding="utf-8")
            with self.assertRaises(TypusError):
                client.replay_ir(book, artifact)
        with self.assertRaises(TypusError):
            client.verify(ROOT / "examples/Peano.typ", "sample", "Vec(Int,0)")


if __name__ == "__main__":
    unittest.main()
