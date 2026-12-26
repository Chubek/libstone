"""Minimal TeX-source class and package loading without trusted scripts."""
import os
import pathlib
import subprocess
import sys
import tempfile

latex = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    env = os.environ.copy()
    for name in ("QUOINTEX_TEXLIB", "QUOINTEX_FORMAT", "TEXINPUTS", "TEXFORMATS"):
        env.pop(name, None)

    def run(source):
        return subprocess.run([latex, "-f", "text", "-"], input=source.encode(),
                              cwd=root, env=env, capture_output=True, timeout=30)

    (root / "custom.cls").write_text(r"\newcommand{\classword}{class}")
    (root / "nested.sty").write_text(r"\newcommand{\nestedword}{package}")
    (root / "words.sty").write_text(
        r"\usepackage{nested}\newcommand{\packageword}{\nestedword}")
    result = run(r"\documentclass{custom}\usepackage{words,words}\classword\ and \packageword.")
    assert result.returncode == 0, result.stderr
    assert b"class and package." in result.stdout, result.stdout
    assert run(r"\packageword").returncode != 0
    assert run(r"\usepackage{missing}").returncode != 0
    (root / "bad.sty").write_text(r"\notasupportedcommand")
    assert run(r"\usepackage{bad}").returncode != 0
