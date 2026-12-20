"""End-to-end tests for the standalone Lua source builder."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
LUA = next((shutil.which(name) for name in ("lua", "lua5.4", "lua5.3")
            if shutil.which(name)), None)


@unittest.skipUnless(LUA, "Lua 5.3+ is not installed")
class LuaIntegration(unittest.TestCase):
    def generate(self, script):
        result = subprocess.run([LUA, "-"], input=script, cwd=ROOT, text=True,
                                capture_output=True, timeout=8)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout

    def cli(self, *args, succeeds=True):
        result = subprocess.run([sys.executable, "typus", *map(str, args)],
                                cwd=ROOT, text=True, capture_output=True, timeout=8)
        self.assertNotIn("Traceback", result.stderr)
        if succeeds:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
        return result

    def test_generated_declarations_and_semantics(self):
        source = self.generate(r'''
package.path = "./lua/?.lua;" .. package.path
local b = require("typus").book("LuaDemo")
b:primitive("Token"):primitive("Box", "Type", {{"A", "Type"}})
 :opaque("Handle"):alias("Text", "String"):alias("Id", "A", {{"A", "Type"}})
 :newtype("UserId", "Int")
 :record("Entry", {{"key", "String"}, {"value", "A"}}, {{"A", "Type"}})
 :variant("Option", {{"None", {}}, {"Some", {"A"}}}, {{"A", "Type"}})
io.write(b:source())
''')
        with tempfile.TemporaryDirectory() as directory:
            book = Path(directory) / "lua.typ"
            book.write_text(source, encoding="utf-8")
            self.cli("check", book)
            self.assertEqual(self.cli("normalize", book, "unUserId(MkUserId(4))").stdout.strip(), "4")
            self.assertEqual(self.cli("normalize", book,
                'Entry_value(Int,MkEntry(Int,"x",42))').stdout.strip(), "42")
            self.cli("verify", book, "Some(Int,42)", "Option(Int)")
            self.cli("verify", book, "Some(Int,True)", "Option(Int)", succeeds=False)

    def test_checker_rejects_bad_lua_generated_type(self):
        source = self.generate(r'''
package.path = "./lua/?.lua;" .. package.path
io.write(require("typus").book("Bad"):alias("Oops", "Missing"):source())
''')
        with tempfile.TemporaryDirectory() as directory:
            book = Path(directory) / "bad.typ"
            book.write_text(source, encoding="utf-8")
            result = self.cli("check", book, succeeds=False)
            self.assertIn("unknown name", result.stderr)


if __name__ == "__main__":
    unittest.main()
