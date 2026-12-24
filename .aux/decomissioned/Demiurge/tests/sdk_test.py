import ctypes
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "SDK"))
import demiurge as sdk

EX = ROOT / "examples"
PLUGIN = EX / "affine.lua"


class Extensions(unittest.TestCase):
    def execute(self, source, *argv, data="", env=None):
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder, "program.py")
            program.write_text(source)
            proc = subprocess.run([sys.executable, program, *argv], input=data, text=True,
                                  env=env, capture_output=True, timeout=15)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            return proc.stdout

    def test_ls(self):
        src = sdk.compile_file(EX / "ls.lua")
        self.assertIn("DIALECT = 'demiurge.graph.v1'", src)
        with tempfile.TemporaryDirectory() as folder:
            for name in ("b", ".a", "c"):
                Path(folder, name).touch()
            self.assertEqual(self.execute(src, "--path", folder), "b\nc\n")
            self.assertEqual(self.execute(src, "--path", folder, "-a"), ".a\nb\nc\n")

    def test_semantic_ir(self):
        schedule = sdk.compile_file(EX / "discover.dem", target="schedule")
        obj = json.loads(sdk.compile_file(EX / "discover.dem", target="semantic"))
        self.assertEqual(obj["format"], "ccamr-ir")
        self.assertEqual(obj["bytes"], sdk.native("compile", schedule.rstrip()))
        self.assertEqual(bytes.fromhex(obj["bytes"])[:4], b"CCIR")
        lib = ctypes.CDLL(sdk.LIB)
        host = ctypes.CFUNCTYPE(ctypes.c_int64, ctypes.POINTER(ctypes.c_int64), ctypes.c_size_t)
        seen = []

        @host
        def dispatch(args, n):
            seen.append(args[:n])
            return max(0, args[0])

        lib.demiurge_execute.argtypes = [ctypes.c_char_p, host]
        self.assertEqual(lib.demiurge_execute(obj["bytes"].encode(), dispatch), 0)
        self.assertEqual(seen, [[0], [1], [2, 1, 0], [-2, 2]])
        self.assertNotEqual(lib.demiurge_execute(b"deadbeef", dispatch), 0)

    def test_lua_plugin(self):
        for file in ("calibrate.dem", "calibrate.lua"):
            options = {"plugins": [PLUGIN]}
            listing = sdk.compile_file(EX / file, target="listing", **options)
            self.assertIn("v5 = magnitude -> Int", listing)
            for backend in ("python", "mlvm"):
                app = sdk.compile_file(EX / file, target=backend, **options)
                self.assertEqual(self.execute(app, "-7"), "11\n")
                self.assertEqual(self.execute(app, "8"), "19\n")
        with self.assertRaisesRegex(ValueError, "exhausted"):
            sdk.compile_file(EX / "calibrate.dem", plugins=[PLUGIN], budget=1)

    def test_python_plugin(self):
        spec = '''{!Demiurge:"scale"}
local g = ldemiurge.profiles.create()
g:import("Triple")
g:const("x",2)
g:synthesize("out","triplings","x",2)
return g:emit("out")
'''
        plugins = [EX / "plugin.py"]
        self.assertEqual(self.execute(sdk.compile_source(spec, plugins=plugins)), "18\n")
        self.assertEqual(sdk.compile_source(spec, plugins=plugins, target="outputs"), "2\n")

    def test_inline(self):
        spec = r'''{!Demiurge:"demo"}
local d = require("ldemiurge")
d.libraries.register("Local", {d.ccamr("suffix",{"Text"},"Text",'a0 .. "!"')})
d.backends.register("name",function(ir) return ir.name end)
local g = d.profiles.create()
g:import("Local")
g:const("x",'سلام "a"\\x\n')
g:let("y","suffix","x")
return g:emit("y")
'''
        self.assertEqual(sdk.compile_source(spec, target="name"), "demo")
        self.assertEqual(self.execute(sdk.compile_source(spec)), 'سلام "a"\\x\n!\n')

    def test_standalone(self):
        src = sdk.compile_file(EX / "learn.dem", target="python")
        self.assertNotIn("libdemiurge", src)
        self.assertEqual(self.execute(src, "2", "3", env=dict(os.environ, LDEMIURGE="/absent")), "13\n")
        machine = sdk.compile_file(EX / "machine.dem", target="python")
        self.assertEqual(json.loads(self.execute(machine, data='[["x","plus",1,2]]')), {"x": 3})

    def test_diagnostics(self):
        with self.assertRaisesRegex(ValueError, "profile graph"):
            sdk.compile_source('{!Demiurge:"bad"}\nreturn 1')
        with self.assertRaisesRegex(ValueError, "unknown synthesis method"):
            sdk.compile_source("program P\nsynth x bad\nemit x")
        with self.assertRaisesRegex(ValueError, "duplicate registration"):
            sdk.compile_file(EX / "calibrate.dem", plugins=[PLUGIN, PLUGIN])
        with self.assertRaisesRegex(ValueError, "reserved target"):
            sdk.compile_source('''{!Demiurge:"bad"}
ldemiurge.backends.register("mlvm",function() return "" end)
return ldemiurge.profiles.create()
''')


if __name__ == "__main__":
    unittest.main(verbosity=2)
