"""Compare Quoinstone expansion with an independent e-TeX INITEX instance."""
import pathlib
import subprocess
import sys
import tempfile

probe = pathlib.Path(sys.argv[1]).resolve()
pdftex = sys.argv[2]
cases = [
    (r"\countdef\x=7 \let\y\x \countdef\x=8 \y=11 \x=22 ", r"\the\y;\the\x"),
    (r"\countdef\x=7 \x=12 {\countdef\x=8 \x=99 }", r"\the\x"),
    (r"\countdef\x=7 {\global\countdef\x=8 \x=29 }", r"\the\x"),
    (r"\countdef\x=7 \countdef\y=7 ", r"\ifx\x\y yes\else no\fi"),
    (r"\dimendef\x=7 \x=2pt\relax\advance\x by 3pt\relax", r"\ifdim\x=5pt yes\else no\fi"),
    (r"\toksdef\x=7 \toksdef\y=8 \x={A}\y=\x \x={B}", r"\the\y"),
    ("", r"\ifcase2 A\or B\or C\else D\fi"),
    ("", r"\ifcase-1 A\or B\else C\fi"),
    ("", r"\ifcase7 A\or B\fi X"),
    ("", r"\ifcase1 \ifcase0 A\or B\fi\or yes\or no\else no\fi"),
    ("", r"\unless\ifodd-3 no\else yes\fi"),
    (r"\def\a{X}", r"\if\a Xyes\else no\fi"),
    ("", r"\ifcat AByes\else no\fi;\ifcat A1bad\else ok\fi"),
    (r"\def\one{1}\expandafter\def\csname foo\number1\endcsname{OK}",
     r"\ifcsname foo\one\endcsname\csname foo1\endcsname\else NO\fi"),
    (r"\expandafter\def\csname foo bar\endcsname{SP}\expandafter\def\csname foobar\endcsname{NO}",
     r"\csname foo bar\endcsname;\csname foobar\endcsname"),
    (r"\def\capture#1{}\futurelet\next\capture X", r"\ifx\next Xyes\else no\fi"),
    ("", r"\number-12;\romannumeral1994;\romannumeral-3;"),
]
with tempfile.TemporaryDirectory(prefix="quoinstone-differential-") as tmp:
    source = pathlib.Path(tmp) / "probe.tex"
    for setup, expression in cases:
        # INITEX needs no installed plain/LaTeX format.
        source.write_text(r"\catcode`\{=1 \catcode`\}=2 \catcode`\#=6 " + "\n" +
                          setup + "\n" + r"\immediate\write16{QUOIN:" + expression + "}\n\\end\n")
        ref = subprocess.run([pdftex, "-ini", "-etex", "-interaction=nonstopmode", "-halt-on-error",
                              str(source)], cwd=tmp, capture_output=True, text=True, timeout=15, check=True)
        reference = next(line.removeprefix("QUOIN:") for line in ref.stdout.splitlines()
                         if line.startswith("QUOIN:"))
        q = subprocess.run([probe], input=setup + r"\edef\qresult{" + expression + r"}\qresult",
                           capture_output=True, text=True, timeout=15, check=True)
        if q.stdout != reference:
            raise AssertionError((setup, expression, reference, q.stdout))
print(f"{len(cases)} independent e-TeX differential cases passed")
