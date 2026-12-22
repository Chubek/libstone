#!/usr/bin/env python3
"""Small independent-reference checks; optional tools are reported as SKIP."""
import argparse
import pathlib
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def command(args, *, data=None, cwd=None):
    p = subprocess.run([str(x) for x in args], input=data, cwd=cwd,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
    if p.returncode:
        raise RuntimeError(f"{args[0]} exited {p.returncode}:\n"
                           + (p.stdout + p.stderr).decode("utf-8", "replace")[-4000:])
    return p.stdout


def normalize(data):
    return " ".join(data.decode("utf-8").split())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=pathlib.Path, help="directory containing quointex and quoinlatex")
    args = parser.parse_args()
    build = args.build.resolve()
    tex, latex = build / "quointex", build / "quoinlatex"
    for path in (tex, latex):
        if not path.is_file():
            parser.error(f"missing executable: {path}")
    tools = {name: shutil.which(name) for name in
             ("pdftex", "pdflatex", "pdftotext", "qpdf", "gs", "xmllint")}
    failures = 0

    def check(name, dependencies, fn):
        nonlocal failures
        missing = [d for d in dependencies if not tools[d]]
        if missing:
            print(f"SKIP {name}: missing {', '.join(missing)}")
            return
        try:
            fn()
            print(f"PASS {name}")
        except (RuntimeError, ValueError, ET.ParseError, OSError, subprocess.TimeoutExpired) as e:
            failures += 1
            print(f"FAIL {name}: {e}")

    with tempfile.TemporaryDirectory(prefix="quoin-conformance-") as tmp:
        root = pathlib.Path(tmp)

        def diff(name, frontend, ref, prefix, body, suffix, quoin_source):
            source = (prefix + body + suffix).encode()
            (root / "reference.tex").write_bytes(source)
            command([tools[ref], "-interaction=nonstopmode", "-halt-on-error",
                     "-no-shell-escape", "-jobname=reference", "reference.tex"], cwd=root)
            expected = normalize(command([tools["pdftotext"], root / "reference.pdf", "-"]))
            actual = normalize(command([frontend, "-f", "text", "-"],
                                       data=quoin_source.encode()))
            if actual != expected:
                raise ValueError(f"{name}: reference={expected!r}, quoin={actual!r}")

        # Compare extracted text, not PDF bytes, typography, or layout.
        check("plain TeX scoped macro", ("pdftex", "pdftotext"), lambda: diff(
            "plain macro", tex, "pdftex", "\\nopagenumbers\n", r"\def\word{Outer}\word{} {\def\word{Inner}\word} \word",
            r" \bye", r"\def\word{Outer}\word{} {\def\word{Inner}\word} \word"))
        check("plain TeX count arithmetic", ("pdftex", "pdftotext"), lambda: diff(
            "plain count", tex, "pdftex", "\\nopagenumbers\n",
            r"\count0=7 {\count0=4 \advance\count0 by 2 \the\count0;} \the\count0",
            r" \bye", r"\count0=7 {\count0=4 \advance\count0 by 2 \the\count0;} \the\count0"))
        check("LaTeX formatting text", ("pdflatex", "pdftotext"), lambda: diff(
            "latex formatting", latex, "pdflatex",
            "\\documentclass{article}\n\\pagestyle{empty}\n\\begin{document}\n",
            r"Alpha \textbf{bold} and \textit{italic}.",
            "\n\\end{document}\n",
            "\\documentclass{article}\n\\begin{document}\n"
            "Alpha \\textbf{bold} and \\textit{italic}.\n\\end{document}\n"))

        def mathml():
            xml = command([latex, "-f", "mathml", "-"], data=b"$x^2+\\frac{1}{2}$")
            node = ET.fromstring(xml)
            ns = "{http://www.w3.org/1998/Math/MathML}"
            if node.tag != ns + "math":
                raise ValueError(f"unexpected root {node.tag!r}")
            sup, frac = node.find(".//" + ns + "msup"), node.find(".//" + ns + "mfrac")
            if sup is None or frac is None:
                raise ValueError("missing msup or mfrac")
            if ["".join(n.itertext()) for n in sup] != ["x", "2"]:
                raise ValueError("wrong superscript children")
            if ["".join(n.itertext()) for n in frac] != ["1", "2"]:
                raise ValueError("wrong fraction children")
            (root / "mathml.xml").write_bytes(xml)
        check("MathML namespace and selected tree", (), mathml)
        check("MathML independent XML parse", ("xmllint",),
              lambda: command([tools["xmllint"], "--noout", root / "mathml.xml"]))

        source = b"\\documentclass{article}\n\\begin{document}\nHello world.\n\\end{document}\n"
        def make_pdf():
            (root / "quoin.pdf").write_bytes(command([latex, "-f", "pdf", "-"], data=source))
        check("generate PDF", (), make_pdf)
        check("PDF qpdf structural check", ("qpdf",),
              lambda: command([tools["qpdf"], "--check", root / "quoin.pdf"]))
        def pdf_text():
            text = normalize(command([tools["pdftotext"], root / "quoin.pdf", "-"]))
            if text != "Hello world.":
                raise ValueError(f"unexpected extracted text: {text!r}")
        check("PDF Poppler text extraction", ("pdftotext",), pdf_text)
        def make_ps():
            (root / "quoin.ps").write_bytes(command([latex, "-f", "ps", "-"], data=source))
        check("generate PostScript", (), make_ps)
        check("PostScript Ghostscript interpreter", ("gs",),
              lambda: command([tools["gs"], "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE",
                               "-sDEVICE=nullpage", root / "quoin.ps"]))
    print(f"Result: {failures} failed; SKIP means not tested.")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
