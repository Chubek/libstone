"""Compile and exercise the standalone bridge; no Typus installation required."""
import ctypes
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent


class BridgeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.temp.name)
        so = cls.dir / "libtypus_bridge.so"
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-shared", "-fPIC", str(HERE / "typus_bridge.c"),
                        "-o", str(so)], check=True)
        cls.lib = ctypes.CDLL(str(so))
        cls.lib.typus_run.argtypes = [ctypes.c_char_p] * 5
        cls.lib.typus_run.restype = ctypes.c_int
        cls.lib.typus_output.restype = ctypes.c_char_p
        cls.script = cls.dir / "cli with spaces.py"
        cls.script.write_text(
            "import json, sys\n"
            "if sys.argv[1] == 'check':\n"
            " print('bad book', file=sys.stderr); sys.exit(7)\n"
            "print(json.dumps(sys.argv[1:]))\n"
        )

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def run_cli(self, command, book="book.typ", arg1="", arg2=""):
        args = (str(self.script), command, book, arg1, arg2)
        status = self.lib.typus_run(*(s.encode() for s in args))
        return status, self.lib.typus_output().decode()

    def test_exact_arguments_no_shell(self):
        import json
        marker = self.dir / "not-created"
        expr = f"$(touch {marker})"
        status, out = self.run_cli("verify", "book with spaces.typ", expr, "Int")
        self.assertEqual(status, 0)
        self.assertEqual(json.loads(out), ["verify", "book with spaces.typ", expr, "Int"])
        self.assertFalse(marker.exists())

    def test_status_and_stderr(self):
        self.assertEqual(self.run_cli("check"), (7, "bad book\n"))
        status, out = self.run_cli("infer", arg1="x")
        self.assertEqual(status, 0)
        self.assertNotIn("bad book", out)

    def test_reject_invalid_commands_and_arity(self):
        self.assertEqual(self.run_cli("--help")[0], -1)
        self.assertEqual(self.run_cli("verify", arg1="x")[0], -1)
        self.assertEqual(self.run_cli("check", arg1="x")[0], -1)
        self.assertEqual(self.lib.typus_run(None, b"check", b"b", b"", b""), -1)

    def test_output_limit(self):
        self.script.write_text("print('x' * (4 * 1024 * 1024 + 1))\n")
        try:
            status, out = self.run_cli("check")
            self.assertEqual(status, -1)
            self.assertIn("exceeded", out)
        finally:
            self.script.write_text(
                "import json, sys\n"
                "if sys.argv[1] == 'check':\n"
                " print('bad book', file=sys.stderr); sys.exit(7)\n"
                "print(json.dumps(sys.argv[1:]))\n"
            )

    @unittest.skipUnless((HERE.parent / "typus").is_file(), "Typus executable absent")
    def test_real_typus(self):
        script = os.fsencode(HERE.parent / "typus")
        book = os.fsencode(HERE.parent / "examples/Peano.typ")
        status = self.lib.typus_run(script, b"normalize", book, b"Add(2,3)", b"")
        self.assertEqual(status, 0, self.lib.typus_output())
        self.assertEqual(self.lib.typus_output().strip(), b"5")
        self.assertEqual(self.lib.typus_run(script, b"verify", book, b"True", b"Int"), 1)
        self.assertIn(b"expected", self.lib.typus_output())
        self.assertEqual(self.lib.typus_run(script, b"typed-ir", book, b"Add(2,3)", b""), 0)
        import json
        self.assertEqual(json.loads(self.lib.typus_output())["type"], "Nat")
        self.assertEqual(self.lib.typus_run(script, b"typemap", book, b"", b""), 0)
        self.assertEqual(json.loads(self.lib.typus_output())["module"], "Peano")


if __name__ == "__main__":
    unittest.main()
