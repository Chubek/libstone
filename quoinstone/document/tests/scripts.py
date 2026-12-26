"""Both embedded languages, live TeX state, and script-backed format files."""
import os
import pathlib
import subprocess
import sys
import tempfile


tex, latex = (pathlib.Path(name).resolve() for name in sys.argv[1:])


with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    env = {**os.environ, "PATH": str(root / "empty-path")}
    for name in ("QUOINTEX_TEXLIB", "QUOINTEX_FORMAT", "TEXINPUTS", "TEXFORMATS", "TEXMFCNF"):
        env.pop(name, None)

    def run(engine, *args, source=b"", check=True, enable="--trusted-scripts"):
        result = subprocess.run([engine, enable, *args], input=source, cwd=root,
                                env=env, capture_output=True, timeout=30)
        if check:
            assert result.returncode == 0, result.stderr.decode(errors="replace")
        return result

    document = br"""
\count30=15
\lua{
  tex.set_count(30, tex.get_count(30) + 10)
  tex.define("value", "alpha")
  if tex.expand("\\value") ~= "alpha" then error("macro was not defined") end
}
\txl{tex::set_count 30 [expr {[tex::get_count 30] + 17}]}
\ifnum\count30=42 \else \notfortytwo \fi
\iffalse\lua{error("skipped script ran")}\fi
\begin{lu}
  if tex.expand("\\value") ~= "alpha" then error("bad expansion") end
  tex.emit("Lua works.")
\end{lua}
\begin{txl}
  if {[tex::get_count 30] != 42} {error {bad count}}
  tex::emit {Txl works.}
\end{txl}
"""
    text = run(tex, "-f", "text", "-", source=document).stdout
    assert b"Lua works." in text and b"Txl works." in text, text
    assert run(tex, "-", source=document).stdout.startswith(b"%PDF-")
    assert b"Txl only" in run(tex, "-f", "text", "-", enable="--trusted-txl",
                              source=br"\txl{tex::emit {Txl only}}").stdout
    failed = run(tex, "-", source=br'\lua{error("expected failure")}', check=False)
    assert failed.returncode != 0 and b"expected failure" in failed.stderr, failed.stderr

    (root / "style.qlua").write_text('tex.define_class("style", 12, "a4")')
    (root / "words.qtxl").write_text(r"tex::define_package words {\def\word{from a scripted package}}")
    (root / "sample.tex").write_text(r"\documentclass{style}\usepackage{words}A note \word.")
    text = run(latex, "-f", "text", "-o", "-", "sample.tex").stdout
    assert b"A note from a scripted package." in text, text

    (root / "plainstyle.cls").write_text(r"\newcommand{\classword}{class}")
    (root / "plainwords.sty").write_text(r"\newcommand{\packageword}{package}")
    (root / "plain.tex").write_text(
        r"\documentclass{plainstyle}\usepackage{plainwords,plainwords}"
        r"\classword\ and \packageword.")
    text = run(latex, "-f", "text", "-o", "-", "plain.tex").stdout
    assert b"class and package." in text, text
    # Definitions belong to one compilation, not the engine's next document.
    failed = run(latex, "-f", "text", "-", source=br"\packageword", check=False)
    assert failed.returncode != 0, failed.stderr
    (root / "badwords.sty").write_text(r"\unsupportedpackagecommand")
    failed = run(latex, "-f", "text", "-",
                 source=br"\usepackage{badwords}text", check=False)
    assert failed.returncode != 0, failed.stderr

    (root / "setting.qtxl").write_text("tex::set_count 31 27")
    fmt = run(tex, "--format-script", "setting.qtxl", "-",
              source=br"\ifnum\count31=27 Format initialized.\else\badformat\fi")
    assert fmt.stdout.startswith(b"%PDF-"), fmt.stderr

    (root / "setting.qlua").write_text('tex.set_count(31, 27)')
    for extension in ("qlua", "qtxl"):
        run(tex, "-f", "fmt", "-o", "authored.fmt", "setting." + extension)
        document = br"\ifnum\count31=27 Reloaded a scripted format.\else\badformat\fi"
        assert run(tex, "--tex-format", "authored", "-", source=document).stdout.startswith(b"%PDF-")
