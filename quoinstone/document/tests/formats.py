"""CLI and independent format validation; no network or optional Python packages."""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

exe = pathlib.Path(sys.argv[1]).resolve()
tex = pathlib.Path(sys.argv[2]).resolve()
ps = pathlib.Path(sys.argv[3]).resolve()

def run(*args, **kw):
    return subprocess.run([str(exe), *map(str, args)], check=True, **kw)

with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    source = root / "demo.tex"
    source.write_text(r"""\documentclass[12pt,a4paper]{article}
\title{Demo}
\author{A. Writer}
\begin{document}
\maketitle
\section{Hello}\label{hello}
\textbf{Bold} and فارسی. \texttt{code}.
\par
\begin{enumerate}\item First\item Second\end{enumerate}
See \ref{hello}. $x^2+\frac{1}{2}$
$$\left(\sqrt[3]{\frac{a}{b}}\right)^2$$
\newpage
Second page.
\end{document}
""", encoding="utf-8")
    outputs = {}
    for fmt in ("html", "xhtml", "pdf", "ps", "epub", "md", "text", "docir", "mathml"):
        target = root / ("output." + fmt)
        run("-f", fmt, "-o", target, source)
        outputs[fmt] = target
        assert target.stat().st_size > 0, fmt
    html = outputs["html"].read_text()
    assert "<code>code</code>" in html and "<strong>Bold</strong>" in html and "فارسی" in html and "<mfrac>" in html
    ET.parse(outputs["xhtml"])
    assert outputs["pdf"].read_bytes().startswith(b"%PDF-")
    if shutil.which("pdfinfo"):
        info = subprocess.check_output(["pdfinfo", str(outputs["pdf"])], text=True)
        assert any(line.startswith("Pages:") and line.split()[-1] == "2" for line in info.splitlines()), info
    if shutil.which("pdftotext"):
        extracted = subprocess.check_output(["pdftotext", str(outputs["pdf"]), "-"], text=True)
        assert "Bold" in extracted and "Second page" in extracted, extracted
        assert "فارسی" in extracted or "یسراف" in extracted, extracted
    assert outputs["ps"].read_bytes().startswith(b"%!PS-Adobe-3.0")
    assert b"%%QuoinMath: 1" in outputs["ps"].read_bytes()
    mathml = subprocess.check_output([str(ps), "--mathml", str(outputs["ps"])])
    ET.fromstring(mathml)
    assert mathml == outputs["mathml"].read_bytes()
    # QuoinPS rejects malformed semantic records rather than evaluating PostScript.
    assert subprocess.run([str(ps), "--mathml"], input=b"%%QuoinMath: 1\n%%QuoinMathData: 0G\n", capture_output=True).returncode != 0
    assert subprocess.run([str(ps), "--mathml"], input=b"%!PS\nshowpage\n", capture_output=True).returncode != 0
    assert subprocess.run([str(tex), "-f", "text", "-"], input=b"\\section{not plain}", capture_output=True).returncode != 0
    assert b"plain" in subprocess.check_output([str(tex), "-f", "text", "-"],input=b"plain $x^2$")
    assert b"not plain" in subprocess.check_output([str(exe), "-f", "text", "-"],input=b"\\section{not plain}")
    if shutil.which("gs"):
        subprocess.run(["gs", "-q", "-dBATCH", "-dNOPAUSE", "-sDEVICE=nullpage", str(outputs["ps"])], check=True)
    with zipfile.ZipFile(outputs["epub"]) as z:
        assert z.namelist()[0] == "mimetype"
        assert z.getinfo("mimetype").compress_type == zipfile.ZIP_STORED
        assert z.read("mimetype") == b"application/epub+zip"
        assert z.testzip() is None
        for p in ("META-INF/container.xml", "EPUB/package.opf", "EPUB/nav.xhtml", "EPUB/document.xhtml"):
            ET.fromstring(z.read(p))
    assert "**Bold**" in outputs["md"].read_text()
    assert "فارسی" in outputs["text"].read_text()
    assert "document" in outputs["docir"].read_text()
    # Deterministic output from the same source, and failed compilation never replaces a good file.
    second = root / "second.epub"
    run("-f", "epub", "-o", second, source)
    assert second.read_bytes() == outputs["epub"].read_bytes()
    target = root / "existing.html"
    target.write_text("KEEP")
    bad = root / "bad.tex"
    bad.write_text(r"\undefined")
    assert subprocess.run([str(exe), "-f", "html", "-o", str(target), str(bad)], capture_output=True).returncode != 0
    assert target.read_text() == "KEEP"
    assert run("-f", "text", "-", input=b"stdin test", capture_output=True).stdout.startswith(b"stdin test")
    # Trusted evaluation is explicitly enabled, never an ambient document capability.
    trusted = subprocess.run([str(exe), "--trusted-ccamr", "-f", "text", "-"],
                             input=b'\\quoinccamr{return "trusted"}', capture_output=True)
    if trusted.returncode != 0:
        assert b"this build has no CCAMR adapter" in trusted.stderr, trusted.stderr
    else:
        assert b"trusted" in trusted.stdout
    plain = subprocess.run([str(exe), "-f", "text", "-"],
                           input=b'\\quoinccamr{return "trusted"}', capture_output=True)
    assert plain.returncode != 0
print("format tests passed")
