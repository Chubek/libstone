"""Smoke tests for domtexrc (run: python3 -m unittest discover -s tests)."""

import io
import json
import tarfile
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

from domtexrc.cli import main as cli_main
from domtexrc.dsl import load_rc
from domtexrc.packages import (list_installed, packages_from_model,
                               validate)

RC = """\
document {
  name "Demo"
  format "DOMLaTeX"
}
structure {
  index "main.ltx"
  sections [::this::glob sections/*.ltx]
  support { packages [::this::glob support/*.sty] }
  stdlib $DOMLaTeXStdlibPath
}
packages {
  dir "texmf"
  remote {
    name "httppkg"
    origin "ORIGIN"
    ref "1.0"
  }
  local {
    name "localpkg"
    path "vendor/localpkg"
  }
}
commands { hello "printf hello" }
"""


class DslTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "sections").mkdir()
        (self.root / "sections" / "a.ltx").write_text("hi")
        (self.root / "support").mkdir()
        (self.root / "support" / "x.sty").write_text("x")
        self.rc = self.root / "DOMTeXrc"
        self.rc.write_text(RC)

    def tearDown(self):
        self.tmp.cleanup()

    def test_model(self):
        model, interp = load_rc(self.rc)
        self.assertEqual(model["document"]["name"], "Demo")
        self.assertEqual(model["structure"]["index"], "main.ltx")
        self.assertEqual(interp.split(model["structure"]["sections"]),
                         ["sections/a.ltx"])
        self.assertEqual(model["structure"]["stdlib"],
                         "domimpl/domtex/domlatex/stdlib")
        self.assertEqual(model["packages"]["dir"], "texmf")
        _, entries = packages_from_model(model)
        self.assertEqual([(p.kind, p.name) for p in entries],
                         [("remote", "httppkg"), ("local", "localpkg")])
        self.assertEqual(validate(entries), [])
        self.assertEqual(model["commands"]["hello"], "printf hello")

    def test_unknown_outside_block_fails(self):
        bad = self.root / "BAD"
        bad.write_text("frobnicate now\n")
        with self.assertRaises(Exception):
            load_rc(bad)

    def test_cli_show_validate_list(self):
        for cmd in (["show"], ["validate"], ["list"]):
            buf = io.StringIO()
            with redirect_stdout(buf):
                code = cli_main(["-f", str(self.rc)] + cmd)
            self.assertEqual(code, 0)
            self.assertTrue(buf.getvalue().strip())


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        vendor = self.root / "vendor" / "localpkg"
        vendor.mkdir(parents=True)
        (vendor / "DOMTeXrc").write_text(
            "document { name \"localpkg\" }\n"
            "structure { support { packages [::this::glob *.sty] } }\n")
        (vendor / "localpkg.sty").write_text("stuff")
        (vendor / "notes.txt").write_text("not shipped")
        # tarball fixture served over file:// for the http path.
        tardir = self.root / "tardir" / "httppkg"
        tardir.mkdir(parents=True)
        (tardir / "DOMTeXrc").write_text(
            "document { name \"httppkg\" }\n"
            "structure { support { packages [::this::glob *.sty] } }\n")
        (tardir / "httppkg.sty").write_text("remote stuff")
        tarball = self.root / "httppkg.tar.gz"
        with tarfile.open(tarball, "w:gz") as tf:
            tf.add(tardir, arcname="httppkg")
        rc = RC.replace("ORIGIN", tarball.as_uri())
        self.rc = self.root / "DOMTeXrc"
        self.rc.write_text(rc)

    def tearDown(self):
        self.tmp.cleanup()

    def test_install_all(self):
        code = cli_main(["-f", str(self.rc), "install"])
        self.assertEqual(code, 0)
        texmf = self.root / "texmf" / "packages"
        self.assertTrue((texmf / "localpkg" / "localpkg.sty").is_file())
        self.assertFalse((texmf / "localpkg" / "notes.txt").exists())
        self.assertTrue((texmf / "httppkg" / "httppkg.sty").is_file())
        manifests = {m["name"]: m
                     for m in list_installed(self.root / "texmf")}
        self.assertEqual(set(manifests), {"localpkg", "httppkg"})
        self.assertEqual(manifests["httppkg"]["ref"], "1.0")

    def test_install_unknown_name_fails(self):
        code = cli_main(["-f", str(self.rc), "install", "nope"])
        self.assertEqual(code, 1)

    def test_run(self):
        buf = io.StringIO()
        with redirect_stdout(buf):
            code = cli_main(["-f", str(self.rc), "run", "hello"])
        self.assertEqual(code, 0)
        self.assertIn("hello", buf.getvalue())


if __name__ == "__main__":
    print(json.dumps({"domtexrc-tests": "use unittest discover"}))
    unittest.main()
