"""Black-box compiler, generated executable and embedding tests."""
import json
import os
from pathlib import Path
import pty
import runpy
import select
import subprocess
import sys
import tempfile
import types
import unittest
from unittest.mock import patch, MagicMock

ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT / "bin/demiurge"


def invoke(*args, data="", error=None):
    r = subprocess.run(args, input=data, capture_output=True, timeout=15, text=True)
    if error is not None:
        assert r.returncode and error in r.stderr, (args, r.stderr, r.stdout)
    elif r.returncode:
        raise AssertionError((args, r.stderr))
    return r.stdout


class TestPrograms(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.dir = Path(temp.name)
        for src in (ROOT / "examples").glob("*.dem"):
            plugins = ["--plugin", src.with_name("affine.lua")] if src.stem == "calibrate" else []
            invoke(COMPILER, *plugins, src, "-o", cls.dir / src.stem)

    def test_list(self):
        folder = self.dir / "files"
        folder.mkdir()
        for name in (".hidden", "alpha", "beta"):
            (folder / name).touch()
        self.assertEqual(invoke(self.dir / "list", "--path", folder), "alpha\nbeta\n")
        self.assertEqual(invoke(self.dir / "list", "--path", folder, "-ar"), "beta\nalpha\n.hidden\n")
        invoke(self.dir / "list", "--path", folder / "missing", error="missing")

    def test_filter(self):
        text = "aha\nbee\naha\nape\nArt\n"
        self.assertEqual(invoke(self.dir / "filter", "^a", data=text), "aha\nape\n")
        self.assertEqual(invoke(self.dir / "filter", "^z", data=text), "")

    def test_search(self):
        self.assertEqual(invoke(self.dir / "discover", "1", "8"), "7\n")
        self.assertEqual(invoke(self.dir / "learn", "7", "-6", "5"), "74\n")
        self.assertEqual(invoke(self.dir / "derive", "10 -3 35"), "42\n")
        invoke(COMPILER, ROOT / "examples/discover.dem", "--budget", "1", error="budget exhausted")
        invoke(COMPILER, "-", data='program P\nconst a 1\nimport Math\nlet x add ? ?\ndistinct x\nemit x',
               error="no solution")
        invoke(COMPILER, "-", data='program P\nconst a 1\nimport Math\nderive x Bool from a via decimal\nemit x',
               error="frontier exhausted")
        invoke(COMPILER, "-", data='program P\nuse CLI\narg xs Ints "x"\nlearn x "[[[],42]]" xs\nemit x',
               error="no matching pipeline")

    def test_library(self):
        api = runpy.run_path(str(self.dir / "library"))["run"]
        self.assertEqual(api(scores=[-1, 2, 5]), [29])
        with self.assertRaisesRegex(ValueError, "positive"):
            api(scores=[-1])
        with self.assertRaises(TypeError):
            api(scores=[False])

    def test_ir(self):
        exe = self.dir / "machine"
        code = '[["a","plus",1,2],["b","times",{"ref":"a"},14]]'
        self.assertEqual(json.loads(invoke(exe, data=code)), {"a": 3, "b": 42})
        self.assertEqual(json.loads(invoke(exe, "--check", data=code))["b"], "Int")
        self.assertEqual(json.loads(invoke(exe, "--schema"))["less"]["result"], "Bool")
        for bad, msg in [('["a","plus",1,true]', "expected Int"),
                         ('["a","plus",1,{"ref":"a"}]', "reference"),
                         ('["a","bad"]', "opcode"), ('["a","times"]', "arity"),
                         ('["a","plus",1,1],["a","plus",1,1]', "duplicate")]:
            invoke(exe, data=f"[{bad}]", error=msg)

    def test_ui_events(self):
        self.assertEqual(invoke(self.dir / "counter", "--step", "4", "--batch",
                                "--press", "Increase", "--press", "Increase"), "8\n")
        invoke(self.dir / "counter", "--batch", "--press", "Bad", error="unknown button")

    def test_gui_callbacks(self):
        # Headless doubles exercise field bindings, buttons and result rendering.
        app = runpy.run_path(str(self.dir / "counter"))
        tk = types.ModuleType("tkinter")
        tk.Tk = MagicMock()
        tk.ttk = MagicMock()
        bindings = []

        class Var:
            def __init__(self, value=None):
                self.value = value
                bindings.append(self)

            def set(self, value):
                self.value = value

            def get(self):
                return self.value

        tk.StringVar = Var
        with patch.dict(sys.modules, tkinter=tk), patch.object(sys, "argv", ["Counter"]):
            app["main"]()
            buttons = {c.kwargs["text"]: c.kwargs["command"] for c in tk.ttk.Button.call_args_list}
            bindings[1].set("12")
            buttons["Increase"]()
            self.assertEqual(bindings[-1].get(), "12")
            buttons["Decrease"]()
            self.assertEqual(bindings[-1].get(), "0")

    def test_curses(self):
        master, slave = pty.openpty()
        try:
            with subprocess.Popen([self.dir / "counter", "--ui", "tui"], stdin=slave, stdout=slave,
                                  stderr=slave, env=dict(os.environ, TERM="xterm")) as proc:
                try:
                    self.assertTrue(select.select([master], [], [], 5)[0])
                    screen = os.read(master, 8192)
                    os.write(master, b"jj\nq")
                    self.assertEqual(proc.wait(timeout=5), 0, screen)
                finally:
                    if proc.poll() is None:
                        proc.kill()
        finally:
            os.close(slave)
            os.close(master)

    def test_extensions(self):
        (self.dir / "Brand.dprof").write_text("use CLI\nimport Custom\n")
        (self.dir / "Custom.dlib").write_text('require cli\noperator shout Text -> Text "a0.upper()"\n')
        src = self.dir / "local.dem"
        src.write_text('program P\nuse Brand CLI\nlet x shout "سلام # world"\nemit x')
        invoke(COMPILER, src, "-o", self.dir / "local")
        self.assertEqual(invoke(self.dir / "local"), "سلام # WORLD\n")
        (self.dir / "Custom.dlib").write_text("use Brand\n")
        invoke(COMPILER, src, error="cyclic")

    def test_ir_stages(self):
        src = ROOT / "examples/discover.dem"
        for stage in ("ast", "hir", "mir", "lir"):
            result = json.loads(invoke(COMPILER, src, "--emit", stage))
            if stage == "mir":
                self.assertEqual(result["nodes"][-1]["args"], [1, 0])
                self.assertEqual(result["candidates"], 2)
        self.assertIn("solve(", invoke(COMPILER, src, "--emit", "mull"))
        self.assertIn("v1 -> v2", invoke(COMPILER, src, "--emit", "dot"))
        self.assertEqual(invoke(COMPILER, src), invoke(COMPILER, src))
        lir = invoke(COMPILER, "-", "--emit", "lir", data="program P\nconst dead 42\nconst x 1\nemit x")
        self.assertNotIn("dead", lir)

    def test_diagnostics_and_atomicity(self):
        target = self.dir / "old"
        target.write_text("before")
        for spec, error in [
            ("program P @", ":1:"),
            ("program P\nimport Files", "missing capability"),
            ('program P\narg x Text "foo"', "requires cli"),
            ("program P\nemit x", "undefined"),
            ("program P\nconst x 1\nconst x 2", "duplicate"),
            ('program P\nimport Math\nlet x add "a" 2', "expected Int"),
            ('program P\nimport Text\nlet x lower ?\nemit x', "no compatible"),
            ('program P\noperator op -> Text "a1"\nlet x op\nemit x', "unbound operand"),
        ]:
            invoke(COMPILER, "-", "-o", target, data=spec, error=error)
            self.assertEqual(target.read_text(), "before")

    def test_operator_examples(self):
        # Compile all example-bearing modules together, then run each witness
        # through the generated verifier, interpreter and result type check.
        modules = []
        examples = {}
        for path in sorted((ROOT / "std").glob("*.dlib")):
            lines = path.read_text(encoding="utf8").splitlines()
            if not any(line.startswith("# example ") for line in lines):
                continue
            modules.append(path.stem)
            for i, line in enumerate(lines):
                if line.startswith("operator "):
                    self.assertTrue(lines[i-1].startswith("# example "), line)
                    name = line.split()[1]
                    self.assertNotIn(name, examples)
                    examples[name] = json.loads(lines[i-1][10:])
        self.assertGreaterEqual(len(modules), 30)
        self.assertGreaterEqual(len(examples), 150)
        lines = ["program Witnesses", "use IR", "import " + " ".join(modules)]
        lines.extend(f"opcode {name} {name}" for name in examples)
        exe = self.dir / "witnesses"
        invoke(COMPILER, "-", "-o", exe, data="\n".join(lines))
        execute = runpy.run_path(str(exe))["execute"]
        for name, (args, expected) in examples.items():
            with self.subTest(operator=name):
                actual = execute([["result", name, *args]])["result"]
                self.assertEqual(json.dumps(actual, sort_keys=True),
                                 json.dumps(expected, sort_keys=True))
        for name, args in [
            ("dotProduct", [[1], []]), ("transposeTable", [[[1], []]]),
            ("byteLength", [1]), ("hexEncode", [[256]]), ("base64Decode", ["?!"]),
            ("intPower", [2, -1]), ("objectSize", [[]]), ("jsonCount", [{}]),
            ("objectSelect", [[], []]),
            ("utf8Decode", [[255]]), ("dateOrdinal", ["2023-02-29"]),
        ]:
            with self.subTest(invalid=name), self.assertRaises((ValueError, TypeError)):
                execute([["result", name, *args]])

    def test_compose_standard_libraries(self):
        exe = self.dir / "report"
        invoke(COMPILER, ROOT / "examples/report.dem", "-o", exe)
        self.assertEqual(invoke(exe, data="Café\nCAFE\u0301\nTea\nTea\nTea\n"),
                         "<ul><li>tea</li><li>café</li></ul>\n")
        source = exe.read_text()
        self.assertIn("import unicodedata", source)
        self.assertNotIn("import urllib", source)
        self.assertNotIn("def writeTable", source)

    def test_all_library_expressions(self):
        modules = sorted((ROOT / "std").glob("*.dlib"))
        lines = ["program All", "use IR Unix", "import " + " ".join(p.stem for p in modules)]
        for p in modules:
            for line in p.read_text().splitlines():
                if line.startswith("operator "):
                    name = line.split()[1]
                    lines.append(f"opcode {name} {name}")
        invoke(COMPILER, "-", "--emit", "check", data="\n".join(lines))


if __name__ == "__main__":
    unittest.main(verbosity=2)
